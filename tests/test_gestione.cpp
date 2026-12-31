#include "collegamentocassa.h"
#include "dialogoprezzi.h"
#include "dimostrativi.h"
#include "finestragestione.h"
#include "locale/archiviolocale.h"
#include "vistaarticoli.h"
#include "schedaarticolo.h"
#include "vistapalmare.h"
#include "vistacruscotto.h"
#include "vistaetichette.h"
#include "dialogoordine.h"
#include "dialogocontrollodati.h"
#include "filetabella.h"
#include "vistaordini.h"
#include "tabellaserver.h"
#include "serverlocale.h"
#include "vistapromozioni.h"
#include "riepilogocommercialista.h"
#include "primainstallazione.h"
#include "cercaovunque.h"
#include "confrontoanni.h"
#include "merceferma.h"
#include "guadagnovendite.h"
#include "andamentoarticolo.h"
#include "dialogogiacenze.h"
#include "stile.h"
#include "tabellaserver.h"
#include <QDoubleSpinBox>
#include <QScopeGuard>
#include <QDir>
#include "fintoserver.h"
#include "openapi.h"
#include "dialogoaruba.h"
#include "archiviofatture.h"
#include "dialogoarchiviofatture.h"
#include "installazioneaggiornamento.h"
#include "locale/aggiornatore.h"
#include "locale/ricercaserver.h"
#include <QApplication>
#include <QHostAddress>
#include <QSignalSpy>
#include <QFontDatabase>
#include <QTabBar>
#include "locale/clientserver.h"
#include <QCheckBox>

#include <QJsonArray>
#include <QUuid>

#include <QListWidget>

#include <QTextDocument>

#include "core/barcode.h"

#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QSpinBox>

#include <QJsonDocument>
#include <QJsonObject>

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>
#include <QComboBox>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QMessageBox>
#include <QtTest>

using namespace mdr;

// Prova la finestra di mdr-gestione senza finestre a schermo.
class TestGestione : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<ArchivioLocale> m_archivio;
    std::unique_ptr<FinestraGestione> m_finestra;

private slots:
    // Come main.cpp di mdr-gestione: le misure (1024x768) valgono solo con lo stile vero
    void initTestCase()
    {
        QApplication::setStyle(QStringLiteral("Fusion"));
        applicaStile(TemaStile::Chiaro);
    }

    // Ogni stile si deve leggere: contrasto 4,5 a 1 (WCAG AA) fra le scritte e i loro sfondi
    void stili_leggibili()
    {
        const auto luce = [](const QColor& c) {
            const auto l = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * l(c.redF()) + 0.7152 * l(c.greenF()) + 0.0722 * l(c.blueF());
        };
        const auto contrasto = [&](const QColor& a, const QColor& b) {
            const double x = luce(a), y = luce(b);
            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };
        QStringList male;
        for (const auto t : tuttiITemi()) {
            const auto& c = coloriStile(t);
            QCOMPARE(temaDaChiave(chiaveTema(t)), t);
            const QList<std::tuple<const char*, QColor, QColor>> coppie{
                {"testo", c.testo, c.superficie}, {"testo su sfondo", c.testo, c.sfondo},
                {"secondario", c.testoSecondario, c.superficie}, {"secondario su sfondo", c.testoSecondario, c.sfondo},
                {"errore", c.pericolo, c.superficie}, {"bene", c.successo, c.superficie},
                {"primario", c.primario, c.superficie}, {"su primario", c.testoSuPrimario, c.primario},
                {"riga scelta", c.testo, c.primarioTenue}};
            for (const auto& [nome, a, b] : coppie)
                if (contrasto(a, b) < 4.5)
                    male << QStringLiteral("%1/%2 %3").arg(nomeTema(t), QLatin1String(nome)).arg(contrasto(a, b), 0, 'f', 1);
        }
        QVERIFY2(male.isEmpty(), qPrintable(male.join(QStringLiteral(", "))));
    }

    // Impostazioni > Stile: vale subito e resta alla prossima apertura
    void stile_scelto_nelle_impostazioni()
    {
        QTemporaryDir cartella;
        const QString file = cartella.filePath("gestione.ini");
        QCOMPARE(caricaTema(file), TemaStile::Chiaro);
        ArchivioLocale archivio(QStringLiteral(":memory:"));
        QVERIFY(archivio.apri());
        FinestraGestione f(archivio, Impostazioni{}, file, QStringLiteral("test"));
        QLabel avviso;
        avviso.setStyleSheet(QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));
        auto* tema = f.findChild<QComboBox*>("impostazioni_tema");
        QVERIFY(tema);
        QCOMPARE(tema->count(), tuttiITemi().size());
        const int i = tema->findData(int(TemaStile::BluNotte));
        tema->setCurrentIndex(i);
        emit tema->activated(i);
        QCOMPARE(temaAttuale(), TemaStile::BluNotte);
        QCOMPARE(caricaTema(file), TemaStile::BluNotte);
        QVERIFY(qApp->palette().color(QPalette::Window).lightness() < 60);
        // Anche le scritte colorate già sullo schermo prendono il colore del nuovo stile
        QVERIFY(avviso.styleSheet().contains(coloriStile(TemaStile::BluNotte).pericolo.name()));
        Impostazioni{}.salva(file);   // salvare le altre impostazioni non tocca lo stile
        QCOMPARE(caricaTema(file), TemaStile::BluNotte);
        applicaStile(TemaStile::Chiaro);
        QVERIFY(avviso.styleSheet().contains(coloriStile(TemaStile::Chiaro).pericolo.name()));
    }

    void ricarico_e_margine_come_systemapp()
    {
        // ACE candeggina: costo 2,15, prezzo 3,40 IVA 22% → SystemApp mostra 29,623% e 22,853%
        const auto costo = Money::fromCents(215), prezzo = Money::fromCents(340);
        QCOMPARE(*ricaricoEffettivoBp(prezzo, costo, 2200), 2962);
        QCOMPARE(*margineBp(prezzo, costo, 2200), 2285);
        QCOMPARE(testoPercentuale(2962), QStringLiteral("29,62%"));
        // Ricarico voluto 30%: 2,15 × 1,30 × 1,22 = 3,4099 → 3,41
        QCOMPARE(prezzoDaRicarico(costo, 3000, 2200).cents(), 341);
        QVERIFY(!ricaricoEffettivoBp(prezzo, Money(), 2200));   // costo zero: niente ricarico
        QCOMPARE(*margineBp(prezzo, Money(), 2200), 10000);
    }

    void ricalcolo_prezzi_vuoto()
    {
        // Senza filtro non si chiede nulla al server: si aspetta la scelta, niente da applicare
        ClientServer client;
        DialogoRicalcoloPrezzi d(client);
        QCOMPARE(d.findChild<QTableWidget*>("prezzi_tabella")->rowCount(), 0);
        QVERIFY(!d.findChild<QPushButton*>("prezzi_applica")->isEnabled());
        QVERIFY(!d.findChild<QPushButton*>("prezzi_lascia")->isEnabled());
        QCOMPARE(d.applicati(), 0);
    }

    // Le righe da rivedere, in arancio, si leggono con ogni stile
    void ricalcolo_prezzi_leggibile()
    {
        const auto luce = [](const QColor& c) {
            const auto l = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * l(c.redF()) + 0.7152 * l(c.greenF()) + 0.0722 * l(c.blueF());
        };
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        const auto prima = temaAttuale();
        const auto rimetti = qScopeGuard([&] { applicaStile(prima); });
        const auto righe = QJsonDocument::fromJson(R"([
            {"codice": "1001", "descrizione": "Deodorante elettrico ricarica fiori", "fornitore": "Fornitore prova", "costo_ultimo": 215,
             "prezzo_attuale": 350, "prezzo_proposto": 358, "aliquota_bp": 2200, "da_rivedere": true},
            {"codice": "1002", "descrizione": "Detersivo piatti", "fornitore": "Fornitore prova", "costo_ultimo": 100,
             "prezzo_attuale": 199, "prezzo_proposto": 189, "aliquota_bp": 2200, "da_rivedere": true},
            {"codice": "1003", "descrizione": "Spugne", "fornitore": "Fornitore prova", "costo_ultimo": 50,
             "prezzo_attuale": 99, "prezzo_proposto": 109, "aliquota_bp": 2200, "da_rivedere": false}])").array();
        QStringList male;
        for (const auto t : tuttiITemi()) {
            applicaStile(t);
            ClientServer client;
            DialogoRicalcoloPrezzi d(client);
            d.mostra(righe);
            auto* tabella = d.findChild<QTableWidget*>("prezzi_tabella");
            QCOMPARE(tabella->rowCount(), 3);
            for (int r = 0; r < 2; ++r)
                for (int c = 0; c < tabella->columnCount(); ++c) {
                    const auto* v = tabella->item(r, c);
                    const QColor velo = v->background().color(), sotto = coloriAttuali().superficie;
                    const auto misto = [&](double a, double b) { return a * velo.alphaF() + b * (1 - velo.alphaF()); };
                    const double fondo = luce(QColor::fromRgbF(misto(velo.redF(), sotto.redF()), misto(velo.greenF(), sotto.greenF()),
                                                               misto(velo.blueF(), sotto.blueF())));
                    const double scritta = luce(v->foreground().style() == Qt::NoBrush ? coloriAttuali().testo : v->foreground().color());
                    const double contrasto = (std::max(fondo, scritta) + 0.05) / (std::min(fondo, scritta) + 0.05);
                    if (contrasto < 3.5)   // era 1,3 con le scritte bianche
                        male << QStringLiteral("%1 riga %2 colonna %3: %4").arg(nomeTema(t)).arg(r).arg(c).arg(contrasto, 0, 'f', 1);
                }
            if (!cartella.isEmpty()) {
                d.show();
                QTest::qWait(40);
                d.grab().save(cartella + QStringLiteral("/ricalcolo_%1.png").arg(chiaveTema(t)));
            }
        }
        QVERIFY2(male.isEmpty(), qPrintable(male.join(QStringLiteral(", "))));
    }

    void cruscotto_mostra_la_giornata()
    {
        ClientServer client;
        VistaCruscotto c(client);
        const auto dati = QJsonDocument::fromJson(R"({
            "giorno": "2031-03-10",
            "oggi": {"incasso": 2200, "scontrini": 2, "resi": 1, "medio": 1100},
            "settimana_scorsa": 2000, "mese": 4200000, "mese_scontrini": 4,
            "giorni": [{"giorno": "2031-03-09", "incasso": 0}, {"giorno": "2031-03-10", "incasso": 2200}],
            "ore": [{"ora": 9, "incasso": 1500}, {"ora": 17, "incasso": 700}],
            "pagamenti": [{"tipo": "buono_pasto", "importo": 1200}],
            "articoli": [{"descrizione": "Detersivo K", "quantita": 2000, "totale": 1200}],
            "da_fare": {"carichi_da_approvare": 2, "prezzi_da_rivedere": 1, "sottoscorta": 0},
            "casse": [{"id": "CASSA1", "descrizione": "", "ultimo_contatto": null, "incasso": 2200}]
        })").object();
        c.mostra(dati);
        QCOMPARE(c.findChild<QLabel*>("cruscotto_incasso")->text(), QStringLiteral("€ 22,00"));
        QVERIFY(c.findChild<QLabel*>("cruscotto_confronto")->text().startsWith("+10%"));
        QCOMPARE(c.findChild<QLabel*>("cruscotto_scontrini")->text(), QStringLiteral("2  (1 resi)"));
        QCOMPARE(c.findChild<QLabel*>("cruscotto_mese")->text(), QStringLiteral("€ 42.000"));
        QCOMPARE(c.findChild<GraficoBarre*>("cruscotto_giorni")->valori(), (QList<qint64>{0, 2200}));
        QCOMPARE(c.findChild<GraficoBarre*>("cruscotto_ore")->valori().size(), 15);   // dalle 7 alle 21
        QCOMPARE(c.findChild<QTableWidget*>("cruscotto_pagamenti")->item(0, 0)->text(), QStringLiteral("Buoni pasto"));
        QCOMPARE(c.findChild<QTableWidget*>("cruscotto_casse")->item(0, 2)->text(), QStringLiteral("mai"));
        // Da fare: solo le voci con qualcosa, e portano alla scheda
        QVERIFY(!c.findChild<QPushButton*>("da_fare_sottoscorta"));
        auto* carichi = c.findChild<QPushButton*>("da_fare_carichi_da_approvare");
        QVERIFY(carichi && carichi->text().startsWith("2 carichi"));
        // Stato del server: avvisi in evidenza
        c.mostraServer(QJsonDocument::fromJson(R"json({"backup": {"at": "2026-10-18T00:30:00Z", "esito": true, "dimensione": 11534336},
            "ripristino": null, "dimensione_database": 157286400, "vendite_in_ritardo": 0,
            "avvisi": ["Prova di ripristino da fare (almeno una al mese)"]})json").object());
        const QString server = c.findChild<QLabel*>("cruscotto_server")->text();
        QVERIFY2(server.contains("11 MB") && server.contains("150 MB") && server.contains("controllo della copia mai"), qPrintable(server));
        // Gli avvisi: parole semplici e un tasto ciascuno, i gravi per primi
        c.mostraSdi(QJsonDocument::fromJson(R"json({"avvisi": ["Fatture elettroniche non collegate"]})json").object());
        const auto testi = c.findChildren<QLabel*>("avviso_testo");
        const auto tasti = c.findChildren<QPushButton*>("avviso_tasto");
        QCOMPARE(testi.size(), 2);
        QVERIFY(testi[0]->text().contains("Fatture elettroniche non collegate"));
        QVERIFY(testi[1]->text().contains("Copia di sicurezza da controllare"));
        QSignalSpy apri(&c, &VistaCruscotto::apri);
        tasti[0]->click();
        QCOMPARE(apri.takeFirst().first().toString(), QStringLiteral("fatture"));
        tasti[1]->click();
        QVERIFY(apri.isEmpty());
        auto* cosaFare = c.findChild<QMessageBox*>("cosa_fare");
        QVERIFY(cosaFare && cosaFare->text().contains("Riavviare il PC del server"));
        cosaFare->close();
        c.mostraSdi({});
        QCOMPARE(c.findChildren<QLabel*>("avviso_testo").size(), 1);
        c.findChild<QPushButton*>("da_fare_prezzi_da_rivedere")->click();
        QCOMPARE(apri.size(), 1);
        QCOMPARE(apri.first().first().toString(), QStringLiteral("prezzi"));
    }

    // MDR_SCREENSHOT=cartella con cruscotto.json (risposta di rpc/cruscotto): immagine del cruscotto
    void schermata_cruscotto()
    {
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        QFile file(cartella + "/cruscotto.json");
        if (cartella.isEmpty() || !file.open(QIODevice::ReadOnly))
            QSKIP("MDR_SCREENSHOT con cruscotto.json non impostata");
        ClientServer client;
        VistaCruscotto c(client);
        c.resize(1280, 800);
        c.show();
        c.mostra(QJsonDocument::fromJson(file.readAll()).object());
        QTest::qWait(50);
        c.grab().save(cartella + "/gestione_cruscotto.png");
    }

    void codice_a_barre_ean()
    {
        // EAN-13 4006381333931: moduli noti (guardie, parità LGLLGG della prima cifra 4)
        const QString m = moduliEan("4006381333931");
        QCOMPARE(m.size(), 95);
        QVERIFY(m.startsWith("101") && m.endsWith("101") && m.mid(45, 5) == "01010");
        QCOMPARE(m.mid(3, 7), QStringLiteral("0001101"));    // 0 in L
        QCOMPARE(m.mid(10, 7), QStringLiteral("0100111"));   // 0 in G
        QCOMPARE(m.mid(50, 7), QStringLiteral("1000010"));   // 3 in R
        QCOMPARE(moduliEan("96385074").size(), 67);           // EAN-8
        QCOMPARE(moduliEan("036000291452").size(), 95);       // 12 cifre: UPC-A
        QVERIFY(moduliEan("4006381333932").isEmpty());        // cifra di controllo sbagliata
        QVERIFY(moduliEan("ABC123").isEmpty());
        // Foglio 3x8: la quarta etichetta è la prima della seconda riga
        const auto& f = formatiEtichette()[3];
        QCOMPARE(f.perFoglio(), 24);
        QCOMPARE(f.posizioneMm(3), QRectF(0, 37.5, 70, 37));
    }

    void etichette_su_pdf()
    {
        // 30 etichette dalla posizione 5 di un 3x8: 20 sul primo foglio, 10 sul secondo
        QList<Etichetta> elenco(30, Etichetta{QStringLiteral("Detersivo piatti limone 1 L"), QStringLiteral("1001"),
                                              QStringLiteral("8001234567880"), Money::fromCents(189)});
        QVERIFY(barcodeValido("8001234567880"));
        QPdfWriter pdf(m_dir.filePath("etichette.pdf"));
        pdf.setResolution(150);
        QCOMPARE(stampaEtichette(pdf, formatiEtichette()[3], elenco, 4), 2);
        QVERIFY(QFileInfo(m_dir.filePath("etichette.pdf")).size() > 1000);
        // Pagina di prova di ogni formato
        for (const auto& formato : formatiEtichette()) {
            QPdfWriter prova(m_dir.filePath("prova.pdf"));
            prova.setResolution(150);
            stampaProvaFoglio(prova, formato);
        }
        QVERIFY(QFileInfo(m_dir.filePath("prova.pdf")).size() > 1000);
        // Nessun formato esce dal foglio A4
        for (const auto& formato : formatiEtichette())
            QVERIFY2(QRectF(0, 0, 210.01, 297.01).contains(formato.posizioneMm(formato.perFoglio() - 1)), qPrintable(formato.nome));

        // Scheda: copie e spunte
        ClientServer client;
        VistaEtichette v(client);
        v.mostra(QJsonDocument::fromJson(R"([
            {"id": 7, "codice": "1001", "descrizione": "Detersivo", "descrizione_breve": "Detersivo",
             "prezzo_vendita": 189, "unita": "PZ", "barcode": "8001234567880", "motivo": "prezzo"},
            {"id": 8, "codice": "3002", "descrizione": "Pane", "descrizione_breve": null,
             "prezzo_vendita": 320, "unita": "KG", "barcode": null, "motivo": "richiesta"}])").array());
        auto* tabella = v.findChild<QTableWidget*>("etichette_tabella");
        qobject_cast<QSpinBox*>(tabella->cellWidget(0, 7))->setValue(3);
        QCOMPARE(v.scelte().size(), 4);
        QCOMPARE(v.scelte().last().unita, QStringLiteral("KG"));
        tabella->item(0, 0)->setCheckState(Qt::Unchecked);
        QCOMPARE(v.idScelte(), (QList<qint64>{8}));

        // MDR_SCREENSHOT: un foglio d'esempio per controllarlo a occhio
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            for (int i = 0; i < formatiEtichette().size(); ++i) {
                const auto& formato = formatiEtichette()[i];
                QImage foglio(int(210 * 4), int(297 * 4), QImage::Format_RGB32);   // 4 punti per mm
                foglio.fill(Qt::white);
                foglio.setDotsPerMeterX(4000);
                foglio.setDotsPerMeterY(4000);
                QPainter p(&foglio);
                QList<Etichetta> prova{
                    {QStringLiteral("Detersivo piatti limone 1 L"), "1001", "8001234567880", Money::fromCents(189)},
                    {QStringLiteral("Pane casereccio"), "3002", {}, Money::fromCents(320), QStringLiteral("KG")},
                    {QStringLiteral("Spugne cucina x3 multiuso abrasive"), "1003", "96385074", Money::fromCents(99)},
                    {QStringLiteral("Profumo CK One EDT 50 ml vaporizzatore"), "5001", "4006381333931", Money::fromCents(3650)}};
                for (int k = 0; k < 4; ++k) {
                    const QRectF mm = formato.posizioneMm(k);
                    const QRectF r(mm.left() * 4, mm.top() * 4, mm.width() * 4, mm.height() * 4);
                    p.setPen(Qt::lightGray);
                    p.drawRect(r);
                    disegnaEtichetta(p, r, prova[k], 4);
                }
                p.end();
                foglio.copy(0, 0, 840, 330).save(cartella + QStringLiteral("/etichette_%1.png").arg(i));
            }
        }
    }

    // Etichette passando i prodotti: il foglio da 12 si riempie, il tredicesimo va sul secondo
    void etichette_passando_i_prodotti()
    {
        const QStringList nomi{"Detersivo piatti limone 1 L", "Carta igienica 4 rotoli", "Spugne cucina x3 multiuso abrasive",
                               "Candeggina classica 2,5 L", "Bagnoschiuma muschio bianco 500 ml", "Pellicola trasparente 30 m",
                               "Shampoo antiforfora uomo 250 ml", "Sacchi spazzatura 50x60 20 pezzi", "Pile stilo AA confezione da 4",
                               "Ammorbidente concentrato lavanda", "Tovaglioli 33x33 2 veli 50 pezzi", "Dentifricio menta 75 ml",
                               "Profumo ambiente 300 ml"};
        const QFont prima = QApplication::font();
        const auto rimetti = qScopeGuard([&] { QApplication::setFont(prima); });
        if (QFontDatabase::families().contains(QStringLiteral("Segoe UI")))   // come su Windows
            QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
        ClientServer client;
        const QString file = m_dir.filePath("etichette.ini");
        VistaEtichette v(client);
        v.impostaFileImpostazioni(file);
        // Di base quella da scaffale, 6 x 3,3 cm
        QVERIFY(v.findChild<QComboBox*>("etichette_formato")->currentText().contains("60×33"));
        v.findChild<QComboBox*>("etichette_formato")->setCurrentIndex(1);
        v.resize(1050, 700);
        v.show();
        auto testo = [&](const char* nome) { return v.findChild<QLabel*>(nome)->text(); };
        auto passa = [&](int i) {
            QString ean = QStringLiteral("80012345%1").arg(1000 + i);
            ean += QString::number(cifraControlloGs1(ean));
            v.aggiungiLetto(QStringLiteral("id%1").arg(i), {nomi[i], QString::number(1001 + i), i == 8 ? QString() : ean,
                                                            Money::fromCents(99 + i * 130)});
        };
        QVERIFY(!v.findChild<QPushButton*>("etichette_stampa_lette")->isEnabled());
        for (int i = 0; i < 12; ++i) {
            passa(i);
            if (i == 6)
                QCOMPARE(testo("etichette_conto"), QStringLiteral("7 su 12"));
        }
        QVERIFY2(testo("etichette_conto").contains("pieno, 12 su 12"), qPrintable(testo("etichette_conto")));
        QCOMPARE(testo("etichette_numero_foglio"), QStringLiteral("Foglio 1 di 1"));
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            QTest::qWait(100);
            v.grab().save(cartella + "/etichette_passa.png");
            for (int k = 0; k < 3; ++k) {   // il foglio stampato: scaffale e i due formati da 12
                QPdfWriter pdf(cartella + QStringLiteral("/etichette_foglio_%1.pdf").arg(k));
                pdf.setResolution(300);
                QCOMPARE(stampaEtichette(pdf, formatiEtichette()[k], v.lette(), 0, true), 1);
            }
        }
        passa(12);
        QCOMPARE(testo("etichette_conto"), QStringLiteral("Foglio 2: 1 su 12"));
        QCOMPARE(testo("etichette_numero_foglio"), QStringLiteral("Foglio 2 di 2"));
        // Lo stesso prodotto due volte: una copia in più, non una riga in più
        passa(12);
        auto* tabella = v.findChild<QTableWidget*>("etichette_lette");
        QCOMPARE(tabella->rowCount(), 13);
        QCOMPARE(v.lette().size(), 14);
        qobject_cast<QSpinBox*>(tabella->cellWidget(0, 3))->setValue(3);
        QCOMPARE(v.lette().size(), 16);
        v.findChild<QPushButton*>("etichette_togli_0")->click();
        QTRY_COMPARE(tabella->rowCount(), 12);
        QCOMPARE(v.lette().first().descrizione, nomi[1]);
        // Il formato scelto si ritrova alla prossima apertura
        v.findChild<QComboBox*>("etichette_formato")->setCurrentIndex(2);
        v.findChild<QCheckBox*>("etichette_linee")->setChecked(false);
        VistaEtichette altra(client);
        altra.impostaFileImpostazioni(file);
        QCOMPARE(altra.findChild<QComboBox*>("etichette_formato")->currentIndex(), 2);
        QVERIFY(!altra.findChild<QCheckBox*>("etichette_linee")->isChecked());
    }

    // Misure scritte a mano: quante per foglio si calcola da solo e il disegno resta dentro l'etichetta
    void etichette_su_misura()
    {
        QCOMPARE(formatoSuMisura(105, 48).perFoglio(), 12);
        QCOMPARE(formatoSuMisura(70, 37).perFoglio(), 24);
        QCOMPARE(formatoSuMisura(63.5, 72, 2.5, 0).perFoglio(), 12);
        QCOMPARE(formatoSuMisura(63.5, 72, 2.5, 0).margineSinistro, 7.25);
        QCOMPARE(formatoSuMisura(210, 297).perFoglio(), 1);
        for (double w = 20; w <= 210; w += 9.5)
            for (double h = 15; h <= 297; h += 13.5)
                for (double spazio : {0.0, 3.0}) {
                    const auto f = formatoSuMisura(w, h, spazio, spazio);
                    QVERIFY2(QRectF(-0.01, -0.01, 210.02, 297.02).contains(f.posizioneMm(0).united(f.posizioneMm(f.perFoglio() - 1))),
                             qPrintable(f.nome));
                }
        const QList<QSizeF> misure{{30, 20}, {38, 21}, {50, 30}, {60, 33}, {60, 40}, {80, 30}, {105, 48}, {70, 100}, {100, 100}, {200, 30}, {200, 140}};
        const QList<Etichetta> prova{
            {QStringLiteral("Bagnoschiuma muschio bianco e vaniglia 500 ml"), "1001", "8001234567880", Money::fromCents(12999)},
            {QStringLiteral("Pane"), "3002", {}, Money::fromCents(320), QStringLiteral("KG")}};
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        const QFont prima = QApplication::font();
        const auto rimetti = qScopeGuard([&] { QApplication::setFont(prima); });
        if (QFontDatabase::families().contains(QStringLiteral("Segoe UI")))
            QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
        constexpr int punti = 8;
        for (const auto& m : misure)
            for (int k = 0; k < prova.size(); ++k) {
                QImage img(int((m.width() + 10) * punti), int((m.height() + 10) * punti), QImage::Format_RGB32);
                img.fill(Qt::white);
                const QRect r(5 * punti, 5 * punti, int(m.width() * punti), int(m.height() * punti));
                QPainter p(&img);
                disegnaEtichetta(p, r, prova[k], punti);
                p.end();
                // Niente inchiostro fuori dall'etichetta
                int fuori = 0, dentro = 0;
                for (int y = 0; y < img.height(); ++y)
                    for (int x = 0; x < img.width(); ++x)
                        if (qGray(img.pixel(x, y)) < 128)
                            ++(r.contains(x, y) ? dentro : fuori);
                const QString nome = QStringLiteral("%1x%2_%3").arg(m.width()).arg(m.height()).arg(k);
                if (!cartella.isEmpty()) {
                    QPainter b(&img);
                    b.setPen(Qt::red);
                    b.drawRect(r);
                    b.end();
                    img.save(cartella + "/misura_" + nome + ".png");
                }
                QVERIFY2(fuori == 0 && dentro > 100, qPrintable(QStringLiteral("%1: %2 fuori").arg(nome).arg(fuori)));
            }

        // Dalla finestra: si scrivono le misure, il foglio cambia e si ricorda
        ClientServer client;
        const QString file = m_dir.filePath("misure.ini");
        VistaEtichette v(client);
        v.impostaFileImpostazioni(file);
        v.resize(1050, 700);
        v.aggiungiLetto("a", prova[0]);
        v.esegui = [&](QDialog& d) {
            d.findChild<QDoubleSpinBox*>("misura_larghezza")->setValue(30);
            [&] { QVERIFY(!d.findChild<QLabel*>("misura_avviso")->text().isEmpty()); }();
            d.findChild<QDoubleSpinBox*>("misura_larghezza")->setValue(80);
            d.findChild<QDoubleSpinBox*>("misura_altezza")->setValue(50);
            [&] {
                QVERIFY(d.findChild<QLabel*>("misura_avviso")->text().isEmpty());
                QCOMPARE(d.findChild<QLabel*>("misura_quante")->text(), QStringLiteral("10 per foglio (2 × 5)"));
            }();
            if (!cartella.isEmpty()) {
                d.show();
                QTest::qWait(60);
                d.grab().save(cartella + "/etichette_misure.png");
            }
            d.findChild<QPushButton*>("misura_ok")->click();
            return d.result();
        };
        v.findChild<QPushButton*>("etichette_misure")->click();
        QCOMPARE(v.findChild<QLabel*>("etichette_conto")->text(), QStringLiteral("1 su 10"));
        QCOMPARE(v.findChild<QSpinBox*>("etichette_inizio")->maximum(), 10);
        // Cambiate di nuovo, sempre su misura
        v.esegui = [&](QDialog& d) {
            d.findChild<QDoubleSpinBox*>("misura_altezza")->setValue(99);
            d.findChild<QPushButton*>("misura_ok")->click();
            return d.result();
        };
        v.findChild<QPushButton*>("etichette_misure")->click();
        QCOMPARE(v.findChild<QLabel*>("etichette_conto")->text(), QStringLiteral("1 su 6"));
        VistaEtichette altra(client);
        altra.impostaFileImpostazioni(file);
        QVERIFY2(altra.findChild<QComboBox*>("etichette_formato")->currentText().contains("80×99"),
                 qPrintable(altra.findChild<QComboBox*>("etichette_formato")->currentText()));
    }

    void proposta_d_ordine()
    {
        ClientServer client;
        DialogoOrdine d(client);
        d.mostra(QJsonDocument::fromJson(R"json([
            {"articolo_id": "a1", "codice": "ORD-1", "descrizione": "Detersivo", "fornitore": "Fornitore A",
             "fornitore_id": "f-a", "codice_fornitore": "DET-9", "unita": "PZ", "giacenza": 10000, "scorta_minima": 0,
             "venduto": 30000, "ordinato": 2000,
             "media_giorno": 1000, "pezzi_collo": 6, "da_ordinare": 6000, "costo_ultimo": 100, "valore": 600},
            {"articolo_id": "a2", "codice": "ORD-4", "descrizione": "Spugna", "fornitore": "Fornitore B",
             "codice_fornitore": null, "unita": "PZ", "giacenza": -2000, "scorta_minima": 0, "venduto": 1000,
             "media_giorno": 33, "pezzi_collo": 1, "da_ordinare": 0, "costo_ultimo": 40, "valore": 0}])json").array());
        QVERIFY(d.findChild<QLabel*>("ordine_totale")->text().startsWith("1 articoli da ordinare da 1 fornitori"));
        QCOMPARE(d.righeEsportate().size(), 1);
        QCOMPARE(d.righeEsportate().first(), (QStringList{"Fornitore A", "ORD-1", "DET-9", "Detersivo", "6", "1,00", "6,00"}));
        // Correzione a mano: 3 spugne
        d.findChild<QTableWidget*>("ordine_tabella")->item(1, 9)->setText("3");
        QCOMPARE(d.righeEsportate().size(), 2);
        QVERIFY(d.findChild<QLabel*>("ordine_totale")->text().contains("7,20"));
        QTextDocument doc;
        d.componi(doc);
        QVERIFY(doc.toPlainText().contains("Fornitore A") && doc.toPlainText().contains("Fornitore B"));
        QCOMPARE(d.findChild<QTableWidget*>("ordine_tabella")->item(0, 7)->text(), QStringLiteral("2"));   // ordinato
        // Ordini da creare: solo le righe con un fornitore in anagrafica (la spugna non ha fornitore_id)
        const auto ordini = d.ordiniDaCreare();
        QCOMPARE(ordini.size(), 1);
        QCOMPARE(ordini.first().value("fornitore_id").toString(), QStringLiteral("f-a"));
        QCOMPARE(ordini.first().value("righe").toArray().first().toObject().value("quantita").toInteger(), 6000);
        QVERIFY(!QUuid::fromString(ordini.first().value("id").toString()).isNull());

        // Testo dell'ordine da stampare o mandare
        QTextDocument ordine;
        VistaOrdini::componi(ordine, QJsonObject{{"numero", 7}, {"fornitore", "Fornitore A"}, {"note", "consegna martedì"}},
                             QJsonDocument::fromJson(R"([{"codice": "ORD-1", "codice_fornitore": "DET-9", "descrizione": "Detersivo",
                                                          "quantita": 6000}])").array());
        const QString testo = ordine.toPlainText();
        QVERIFY2(testo.contains("Ordine n. 7") && testo.contains("DET-9") && testo.contains("consegna martedì") && testo.contains("6"),
                 qPrintable(testo));
    }

    void controllo_dati()
    {
        ClientServer client;
        DialogoControlloDati d(client);
        d.mostraRiepilogo(QJsonDocument::fromJson(R"({"prezzo_zero": 3, "sotto_costo": 0, "giacenza_negativa": 3703,
                                                      "articoli_attivi": 14442})").object());
        auto* problemi = d.findChild<QListWidget*>("controllo_problemi");
        QCOMPARE(problemi->count(), 9);
        QCOMPARE(problemi->item(0)->text(), QStringLiteral("Prezzo a zero  (3)"));
        QCOMPARE(problemi->item(3)->text(), QStringLiteral("Giacenza negativa  (3703)"));
        d.mostraElenco(QJsonDocument::fromJson(R"([{"articolo_id": "x", "codice": "CD-2", "descrizione": "Senza prezzo",
                                                    "dettaglio": "prezzo 0,00"}])").array());
        auto* articoli = d.findChild<QTableWidget*>("controllo_articoli");
        QCOMPARE(articoli->item(0, 2)->text(), QStringLiteral("prezzo 0,00"));
        // Excel di tutto: riepilogo + un foglio per problema con articoli; si rilegge col lettore .xlsx
        const QByteArray xlsx = DialogoControlloDati::excel(
            QJsonDocument::fromJson(R"({"prezzo_zero": 1, "giacenza_negativa": 2, "articoli_attivi": 10})").object(),
            {{"prezzo_zero", QJsonDocument::fromJson(R"([{"codice": "CD-2", "descrizione": "Senza prezzo & co <1>", "dettaglio": "prezzo 0,00"}])").array()}});
        QVERIFY(xlsx.startsWith("PK\x03\x04"));
        const auto letto = leggiXlsx(xlsx);
        QVERIFY(letto);
        QCOMPARE(letto->intestazioni, (QStringList{"Problema", "Articoli", "Cosa fare"}));
        QCOMPARE(letto->righe.first().mid(0, 2), (QStringList{"Prezzo a zero", "1"}));
        QVERIFY(xlsx.contains("Senza prezzo &amp; co &lt;1&gt;"));
        QVERIFY(xlsx.contains("xl/worksheets/sheet2.xml") && !xlsx.contains("xl/worksheets/sheet3.xml"));
        QSignalSpy apri(&d, &DialogoControlloDati::apriArticolo);
        emit articoli->cellDoubleClicked(0, 1);
        QCOMPARE(apri.first().first().toString(), QStringLiteral("CD-2"));
    }

    void tabella_in_excel()
    {
        TabellaServer t({{"descrizione", QStringLiteral("Articolo")},
                         {"quantita", QStringLiteral("Quantità"), ColonnaServer::Quantita},
                         {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro}});
        t.mostra(QJsonDocument::fromJson(R"([{"descrizione": "Detersivo", "quantita": 2500, "totale": 378}])").array());
        const auto f = t.foglio(QStringLiteral("Articoli"));
        QCOMPARE(f.intestazioni, (QStringList{"Articolo", "Quantità", "Totale €"}));
        QCOMPARE(f.righe.first(), (QStringList{"Detersivo", "2,500", "3,78"}));
        const auto letto = leggiXlsx(scriviXlsx({f}));
        QVERIFY(letto);
        QCOMPARE(letto->righe.first(), (QStringList{"Detersivo", "2,500", "3,78"}));
        // Ogni scheda ha il suo pulsante dove serve
        QVERIFY(m_finestra->findChildren<QPushButton*>("esporta_excel").size() >= 5);
    }

    void nome_salvato_dalle_versioni_vecchie()
    {
        QCOMPARE(ClientServer::nomeAccount(QStringLiteral("mario@negozio.lan")), QStringLiteral("mario"));
        QCOMPARE(ClientServer::nomeAccount(QStringLiteral("Mario Rossi")), QStringLiteral("Mario Rossi"));
        QCOMPARE(CollegamentoCassa::prossimaCassa({"CASSA1", "PC-UFFICIO", "cassa2"}), QStringLiteral("CASSA3"));
        QVERIFY(CollegamentoCassa::codiceValido("CASSA1") && !CollegamentoCassa::codiceValido("CASSA 1"));
    }

    // Una cassa non passa a una versione più nuova del server; il PC del server aggiorna tutto insieme
    void aggiornamento_solo_dopo_il_server()
    {
        QByteArray versione = R"(, "versione": "0.5.0")";
        FintoServer finto;
        finto.gestore = [&versione](const FintoServer::Richiesta&) -> FintoServer::Risposta {
            return {200, R"({"servizio": "mondo-del-risparmio", "anon_key": "eyJfinta")" + versione + "}"};
        };
        impostaPcDelServer(false);
        QString motivo;
        QVERIFY(serverPronto("0.5.0", finto.url(), &motivo));
        QVERIFY(serverPronto("0.4.9", finto.url(), &motivo));
        QVERIFY(motivo.isEmpty());
        QVERIFY(!serverPronto("0.5.1", finto.url(), &motivo));
        QVERIFY2(motivo.contains("Aggiorna tutto"), qPrintable(motivo));
        versione.clear();   // server fino alla 0.4.9: non dice la versione, è vecchio
        QVERIFY(!serverPronto("0.5.0", finto.url(), &motivo));
        QVERIFY(motivo.contains("Aggiorna tutto"));
        QVERIFY(!serverPronto("0.5.0", QUrl("http://127.0.0.1:9"), &motivo));   // spento
        QVERIFY2(motivo.contains("non risponde"), qPrintable(motivo));
        QVERIFY(serverPronto("0.5.0", QUrl(), &motivo));   // postazione di prova senza server
        impostaPcDelServer(true);
        QVERIFY(serverPronto("0.5.1", QUrl("http://127.0.0.1:9"), &motivo));
        impostaPcDelServer(false);
    }

    // Aggiornamento pronto: tasto in basso, domanda prima di partire, scheda Impostazioni
    void tasto_aggiorna_tutto()
    {
        // Con una cassa aperta su questo PC l'aggiornamento giustamente non parte
        if (QString altro; altroProgrammaAperto(&altro))
            QSKIP(qPrintable(QStringLiteral("È aperta %1 su questo PC: chiuderla e rifare la prova").arg(altro)));
        impostaPcDelServer(true);
        const QString cartella = m_dir.filePath("agg");
        QVERIFY(QDir().mkpath(cartella));
        Impostazioni imp;
        FinestraGestione f(*m_archivio, imp, cartella + "/g.ini", QStringLiteral("test"));
        f.resize(1280, 760);
        f.show();
        auto* tasto = f.findChild<QPushButton*>("aggiornamento_pronto");
        QVERIFY(tasto && !tasto->isVisible());

        const QString versione = cartella + "/aggiornamenti/9.9.9/";
        QVERIFY(QDir().mkpath(versione));
        const auto scrivi = [&](const QString& nome, const QByteArray& dati) {
            QFile x(versione + nome);
            return x.open(QIODevice::WriteOnly) && x.write(dati) == dati.size();
        };
        QVERIFY(scrivi("p.zip", "zip") && scrivi("p.zip.sig", "firma")
                && scrivi("info.json", R"({"versione": "9.9.9", "zip": "p.zip"})"));
        f.aggiornatore()->impostaVerifica([](const QByteArray&, const QByteArray&) { return true; });
        QVERIFY(f.aggiornatore()->cercaPronto());
        QVERIFY(tasto->isVisible());
        QCOMPARE(tasto->text(), QStringLiteral("Aggiorna tutto alla versione 9.9.9"));

        const auto foto = [](QWidget& w, const QString& nome) {
            if (const auto dove = qEnvironmentVariable("MDR_SCREENSHOT"); !dove.isEmpty())
                w.grab().save(dove + "/agg_" + nome + ".png");
        };
        auto* schede = f.findChild<QTabWidget*>();
        schede->setCurrentIndex(schede->count() - 1);
        QTest::qWait(100);
        foto(f, "impostazioni");
        QString domanda;
        QTimer::singleShot(200, &f, [&] {
            auto* d = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!d)
                return;
            domanda = d->text();
            foto(*d, "domanda");
            d->button(QMessageBox::No)->click();
        });
        QTest::mouseClick(tasto, Qt::LeftButton);
        QVERIFY2(domanda.contains("copia dei dati"), qPrintable(domanda));
        QVERIFY(tasto->isVisible());   // risposto No: resta pronto
        impostaPcDelServer(false);
    }

    void esito_dell_aggiornamento_una_volta_sola()
    {
        QTemporaryDir dati;
        bool riuscito = true;
        QVERIFY(esitoAggiornamento(dati.path(), &riuscito).isEmpty());
        QVERIFY(QDir().mkpath(dati.filePath("aggiornamenti")));
        QFile f(dati.filePath("aggiornamenti/esito.txt"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("ERRORE|Il server non è stato aggiornato: motivo | dettaglio");
        f.close();
        QCOMPARE(esitoAggiornamento(dati.path(), &riuscito), QStringLiteral("Il server non è stato aggiornato: motivo | dettaglio"));
        QVERIFY(!riuscito);
        QVERIFY(esitoAggiornamento(dati.path(), &riuscito).isEmpty());
    }

    void ricerca_del_server_nella_rete()
    {
        QCOMPARE(RicercaServer::chiaveDaPresentazione(R"({"servizio": "mondo-del-risparmio", "anon_key": "eyJabc"})"),
                 QStringLiteral("eyJabc"));
        QVERIFY(RicercaServer::chiaveDaPresentazione(R"({"servizio": "altro", "anon_key": "x"})").isEmpty());
        QVERIFY(RicercaServer::chiaveDaPresentazione("<html>").isEmpty());
        // Indirizzo scritto a mano (prima installazione e Impostazioni)
        QCOMPARE(RicercaServer::completaIndirizzo(QStringLiteral(" 192.168.1.10 ")), QStringLiteral("http://192.168.1.10:8000"));
        QCOMPARE(RicercaServer::completaIndirizzo(QStringLiteral("192.168.1.10:8100/")), QStringLiteral("http://192.168.1.10:8100"));
        QCOMPARE(RicercaServer::completaIndirizzo(QStringLiteral("https://server.lan")), QStringLiteral("https://server.lan"));
        QCOMPARE(RicercaServer::completaIndirizzo(QString()), QString());
        const auto indirizzi = RicercaServer::indirizziDaProvare();
        QCOMPARE(indirizzi.first(), QHostAddress(QHostAddress::LocalHost));   // prima questo PC
        QVERIFY(indirizzi.size() <= 1 + 254 * 8);

        // Un finto server del negozio su questo PC: la ricerca lo trova, con la sua chiave
        FintoServer finto;
        finto.gestore = [](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso == QLatin1String("/mdr/presentazione"))
                return {200, R"({"servizio": "mondo-del-risparmio", "anon_key": "eyJfinta"})"};
            return {404, "{}"};
        };
        RicercaServer ricerca;
        ricerca.attesaMs = 800;
        QSignalSpy finita(&ricerca, &RicercaServer::finita);
        ricerca.cerca(finto.porta());
        QVERIFY(finita.wait(15000));
        const auto trovati = finita.first().first().value<QList<ServerTrovato>>();
        QCOMPARE(trovati.size(), 1);
        QCOMPARE(trovati.first().chiave, QStringLiteral("eyJfinta"));
        QVERIFY(trovati.first().indirizzo.endsWith(QStringLiteral(":%1").arg(finto.porta())));
        QVERIFY(finto.richieste.first().intestazioni.value("apikey").isEmpty());   // senza chiave

        // Indirizzo scritto a mano: la chiave la dà il server
        QSignalSpy presentazione(&ricerca, &RicercaServer::presentazione);
        ricerca.chiedi(finto.url());
        QVERIFY(presentazione.wait(5000));
        QCOMPARE(presentazione.first().at(1).toString(), QStringLiteral("eyJfinta"));
    }

    void tabella_vuota_dice_perche()
    {
        TabellaServer t({{"descrizione", QStringLiteral("Articolo")}});
        t.testoVuoto = QStringLiteral("Nessun carico in attesa");
        t.show();
        t.mostra({});
        auto* vuota = t.findChild<QLabel*>("tabella_vuota");
        QVERIFY(vuota->isVisible());
        QCOMPARE(vuota->text(), QStringLiteral("Nessun carico in attesa"));
        t.mostra(QJsonDocument::fromJson(R"([{"descrizione": "Detersivo"}])").array());
        QVERIFY(!vuota->isVisible());
        t.mostraErrore(QStringLiteral("timeout"));
        QVERIFY(vuota->isVisible());
        QVERIFY(vuota->text().contains("timeout"));
    }

    void icone_dei_tasti_dal_testo()
    {
        QCOMPARE(iconaPerTesto(QStringLiteral("Nuovo articolo")), QStringLiteral("piu"));
        QCOMPARE(iconaPerTesto(QStringLiteral("Nuova fattura…")), QStringLiteral("piu"));
        QCOMPARE(iconaPerTesto(QStringLiteral("+ fornitore")), QStringLiteral("piu"));
        QCOMPARE(iconaPerTesto(QStringLiteral("Esporta in Excel…")), QStringLiteral("esporta"));
        QCOMPARE(iconaPerTesto(QStringLiteral("&Salva")), QStringLiteral("salva"));
        QCOMPARE(iconaPerTesto(QStringLiteral("Chiudi e registra…")), QStringLiteral("spunta"));
        QCOMPARE(iconaPerTesto(QStringLiteral("Chiudi")), QStringLiteral("esci"));
        QCOMPARE(iconaPerTesto(QStringLiteral("Prova collegamento")), QStringLiteral("collegamento"));
        QCOMPARE(iconaPerTesto(QStringLiteral("Proposta d'ordine…")), QStringLiteral("ordini"));
        QVERIFY(iconaPerTesto(QStringLiteral("Annulla")).isEmpty());   // tasti delle finestre: come sono
        QVERIFY(iconaPerTesto(QStringLiteral("Oggi")).isEmpty());
        // Con la gestione aperta ogni tasto che compare prende l'icona disegnata, anche al posto di
        // quella standard di Qt; quelli con "icona_fissa" (la cassa) restano come sono
        const QIcon standard = qApp->style()->standardIcon(QStyle::SP_FileIcon);
        QPushButton nuovo(standard, QStringLiteral("Nuovo articolo"));
        nuovo.show();
        QVERIFY(nuovo.icon().cacheKey() != standard.cacheKey());
        QPushButton fisso(standard, QStringLiteral("Nuovo articolo"));
        fisso.setProperty("icona_fissa", true);
        fisso.show();
        QCOMPARE(fisso.icon().cacheKey(), standard.cacheKey());
        QPushButton altro(standard, QStringLiteral("Oggi"));
        altro.show();
        QCOMPARE(altro.icon().cacheKey(), standard.cacheKey());
    }

    void qr_del_palmare()
    {
        // Lo stesso formato che legge il palmare (aggiornamenti.js, leggiConfigurazione)
        const QString t = testoQrPalmare("http://192.168.1.10:8000", "eyJ.chiave", "github_pat_x");
        QVERIFY(t.startsWith("mdr:"));
        QVERIFY(!t.contains('+') && !t.contains('/') && !t.contains('='));
        const auto o = QJsonDocument::fromJson(QByteArray::fromBase64(t.mid(4).toLatin1(), QByteArray::Base64UrlEncoding)).object();
        QCOMPARE(o.value("server").toString(), QStringLiteral("http://192.168.1.10:8000"));
        QCOMPARE(o.value("apikey").toString(), QStringLiteral("eyJ.chiave"));
        QCOMPARE(o.value("token").toString(), QStringLiteral("github_pat_x"));
        QVERIFY(!QJsonDocument::fromJson(QByteArray::fromBase64(testoQrPalmare("http://x", "k").mid(4).toLatin1(),
                                                                 QByteArray::Base64UrlEncoding)).object().contains("token"));

        // Server su questo PC: il palmare usa l'indirizzo di rete
        QVERIFY(serverLocale("http://localhost:8100"));
        QCOMPARE(serverPerPalmare("http://localhost:8100", "172.19.177.194"), QStringLiteral("http://172.19.177.194:8100"));
        QCOMPARE(serverPerPalmare("http://192.168.1.10:8000", "172.19.177.194"), QStringLiteral("http://192.168.1.10:8000"));
        QVERIFY(!immagineQr(t, 300).isNull());
    }

    void init()
    {
        m_archivio = std::make_unique<ArchivioLocale>(QStringLiteral(":memory:"));
        QVERIFY(m_archivio->apri());
        for (const auto& a : articoliDimostrativi())
            QVERIFY(m_archivio->salvaArticolo(a));
        m_finestra = std::make_unique<FinestraGestione>(*m_archivio, Impostazioni{},
                                                        m_dir.filePath("mdr-gestione.ini"), QStringLiteral("test"));
        m_finestra->show();
    }

    void cleanup()
    {
        m_finestra.reset();
        m_archivio.reset();
    }

    void schede_di_gestione()
    {
        auto* schede = m_finestra->findChild<QTabWidget*>();
        QStringList titoli;
        for (int i = 0; i < schede->count(); ++i)
            titoli << schede->tabText(i);
        QCOMPARE(titoli, (QStringList{"Cruscotto", "Vendite", "Articoli", "Magazzino", "Etichette", "Ordini", "Fornitori", "Promozioni", "Fatture", "Clienti",
                                      "Chiusure", "Resi da verificare", "Operatori", "Negozio", "Palmare",
                                      "Impostazioni"}));
    }

    void menu_a_gruppi()
    {
        auto* schede = m_finestra->findChild<QTabWidget*>();
        auto* barra = static_cast<BarraLaterale*>(schede->tabBar());
        const QSize prima = m_finestra->size();
        QStringList titoli;
        for (int i = 0; i < barra->count(); ++i)
            if (!barra->titoloSopra(i).isEmpty())
                titoli << barra->titoloSopra(i);
        QCOMPARE(titoli, QStringList({"Merce", "Clienti e conti", "Negozio e programma"}));
        QCOMPARE(schede->tabText(0), QStringLiteral("Cruscotto"));
        QCOMPARE(schede->tabText(1), QStringLiteral("Vendite"));
        m_finestra->show();
        // Sullo schermo della cassa ci stanno tutte; con più spazio le voci sono più alte
        m_finestra->resize(1024, 700);
        QCoreApplication::processEvents();
        QVERIFY2(barra->tabRect(barra->count() - 1).bottom() <= schede->height(),
                 qPrintable(QStringLiteral("%1 > %2").arg(barra->tabRect(barra->count() - 1).bottom()).arg(schede->height())));
        const int bassa = barra->tabRect(0).height();
        m_finestra->resize(1280, 960);
        QCoreApplication::processEvents();
        QVERIFY(barra->tabRect(0).height() > bassa);
        // Toccare il titolo di un gruppo non apre niente
        schede->setCurrentIndex(barra->count() - 1);
        int ordini = 0;
        while (!schede->tabText(ordini).startsWith("Ordini"))
            ++ordini;
        QTest::mouseClick(barra, Qt::LeftButton, {}, barra->tabRect(ordini).topLeft() + QPoint(30, 6));
        QCOMPARE(schede->currentIndex(), barra->count() - 1);
        m_finestra->resize(prima);
    }

    void ogni_scheda_sta_in_1024()
    {
        // La gestione si usa su un monitor normale, ma a volte la si apre dal PC della cassa
        // (1024x768): col carattere di Windows e il menu laterale ogni scheda deve starci.
        const QFont prima = QApplication::font();
        if (QFontDatabase::families().contains(QStringLiteral("Segoe UI")))
            QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
        auto* schede = m_finestra->findChild<QTabWidget*>();
        const int menu = schede->tabBar()->sizeHint().width();
        QStringList troppo;
        for (int i = 0; i < schede->count(); ++i) {
            const int larga = schede->widget(i)->minimumSizeHint().width();
            if (!qEnvironmentVariableIsEmpty("MDR_MISURE"))
                qInfo("%s: larga almeno %d (menu %d)", qPrintable(schede->tabText(i)), larga, menu);
            if (menu + larga > 1024)
                troppo << QStringLiteral("%1=%2").arg(schede->tabText(i)).arg(larga);
        }
        const int finestra = m_finestra->minimumSizeHint().width();
        QApplication::setFont(prima);
        QVERIFY2(troppo.isEmpty(), qPrintable(QStringLiteral("menu %1, schede: %2").arg(menu).arg(troppo.join(", "))));
        QVERIFY2(finestra <= 1024, qPrintable(QString::number(finestra)));
    }

    void senza_server_schede_del_server_spente()
    {
        // Nessun server configurato: si lavora solo sugli articoli locali e sulle impostazioni
        // (la scheda Palmare resta, e spiega che prima va configurato il server).
        m_finestra->verificaAccesso();
        auto* schede = m_finestra->findChild<QTabWidget*>();
        for (int i = 0; i < schede->count(); ++i) {
            const auto t = schede->tabText(i);
            QCOMPARE(schede->isTabEnabled(i), t == "Articoli" || t == "Impostazioni" || t == "Palmare");
        }
        QVERIFY(m_finestra->ruolo().isEmpty());
    }

    void niente_registratore_ne_terminale()
    {
        // La gestione non emette scontrini: niente collegamento al registratore.
        QVERIFY(!m_finestra->findChild<QComboBox*>("rt_connessione"));
        QVERIFY(!m_finestra->findChild<QLineEdit*>("rt_indirizzo"));
    }

    void articolo_nuovo_compare_in_elenco()
    {
        auto* tabella = m_finestra->articoli()->findChild<QTableWidget*>();
        QVERIFY(tabella);
        const int prima = tabella->rowCount();
        QCOMPARE(prima, articoliDimostrativi().size());

        Articolo a;
        a.id = QUuid::createUuid();
        a.codice = "9001";
        a.descrizione = "Articolo creato dall'anagrafica";
        a.reparto = "1";
        a.prezzoVendita = Money::fromCents(1234);
        QVERIFY(m_archivio->salvaArticolo(a));

        auto* schede = m_finestra->findChild<QTabWidget*>();
        int articoli = 0;
        while (schede->tabText(articoli) != QLatin1String("Articoli"))
            ++articoli;
        schede->setCurrentIndex(articoli + 1);
        schede->setCurrentIndex(articoli);   // tornando su Articoli la tabella si aggiorna
        QCOMPARE(tabella->rowCount(), prima + 1);
    }

    void dialogo_promozione()
    {
        auto* client = m_finestra->findChild<ClientServer*>();
        // Prezzo speciale 0,99: l'articolo che costa 1,20 è sotto costo
        DialogoPromozione d(*client, {}, QJsonArray{
            QJsonObject{{"id", "a1"}, {"codice", "1001"}, {"descrizione", "Latte"}, {"prezzo_vendita", 150}, {"costo_ultimo", 120}},
            QJsonObject{{"id", "a2"}, {"codice", "1002"}, {"descrizione", "Pasta"}, {"prezzo_vendita", 100}, {"costo_ultimo", 60}},
            QJsonObject{{"articolo_id", "a2"}, {"codice", "1002"}, {"descrizione", "Doppione"}},   // già in elenco
        });
        QCOMPARE(d.numeroArticoli(), 2);
        QVERIFY(d.controlla().contains("nome"));
        d.findChild<QLineEdit*>("promo_nome")->setText("Volantino");
        QVERIFY(d.controlla().contains("prezzo speciale"));
        d.findChild<QLineEdit*>("promo_prezzo")->setText("0,99");
        QVERIFY(d.controlla().isEmpty());
        auto* tabella = d.findChild<QTableWidget*>("promo_articoli");
        QCOMPARE(tabella->item(0, 3)->text(), QStringLiteral("0,99"));
        QVERIFY(tabella->item(0, 5)->text().contains("sotto costo"));
        QVERIFY(tabella->item(1, 5)->text().isEmpty());
        QVERIFY(d.findChild<QLabel*>("promo_riepilogo")->text().contains("1 sotto costo"));
        auto p = d.dati();
        QCOMPARE(p["tipo"].toString(), QStringLiteral("prezzo"));
        QCOMPARE(p["prezzo"].toInteger(), 99);
        QCOMPARE(p["articoli"].toArray().size(), 2);
        QVERIFY(!p["al"].isNull());   // nuova: due settimane, non senza fine

        // 3x2: prezzo medio al pezzo e controllo paga < prendi
        d.findChild<QComboBox*>("promo_tipo")->setCurrentIndex(2);
        QCOMPARE(tabella->item(0, 3)->text(), QStringLiteral("≈ 1,00"));   // 1,50 x 2 / 3
        d.findChild<QSpinBox*>("promo_paga")->setValue(3);
        QVERIFY(d.controlla().contains("meno di quanto si prende"));
        d.findChild<QSpinBox*>("promo_paga")->setValue(2);
        d.findChild<QCheckBox*>("promo_senza_fine")->setChecked(true);
        p = d.dati();
        QCOMPARE(p["quantita"].toInt(), 3);
        QCOMPARE(p["paga"].toInt(), 2);
        QVERIFY(p["al"].isNull());
        QVERIFY(!p.contains("prezzo"));
    }

    void riepilogo_per_il_commercialista()
    {
        // Marzo: chiude il primo trimestre, quindi c'è anche il bollo
        DatiMese d;
        d.mese = QDate(2026, 3, 1);
        auto riga = [](const char* giorno, int bp, const char* natura, qint64 totale, qint64 imponibile) {
            return QJsonObject{{"giorno", giorno}, {"numero_reparto", 1}, {"aliquota_bp", bp}, {"natura", natura},
                               {"totale", totale}, {"imponibile", imponibile}, {"imposta", totale - imponibile}};
        };
        d.venduto = {riga("2026-03-02", 2200, "", 12200, 10000), riga("2026-03-02", 400, "", 10400, 10000),
                     riga("2026-03-03", 2200, "", -1220, -1000),   // reso
                     riga("2026-03-03", 0, "N2", 500, 500)};
        d.incassi = {QJsonObject{{"giorno", "2026-03-02"}, {"terminale_id", "CASSA1"}, {"tipo_pagamento", "contanti"}, {"importo", 20000}},
                     QJsonObject{{"giorno", "2026-03-02"}, {"terminale_id", "CASSA1"}, {"tipo_pagamento", "carta"}, {"importo", 2600}}};
        d.chiusure = {QJsonObject{{"data_ora", "2026-03-02T20:00:00+00:00"}, {"terminale_id", "CASSA1"}, {"rt_matricola", "99MEY000001"},
                                  {"rt_azzeramento", 12}, {"totale_rt", 22600}, {"totale_server", 22600}, {"differenza", 0}, {"quadra", true}},
                      QJsonObject{{"data_ora", "2026-03-03T20:00:00+00:00"}, {"terminale_id", "CASSA1"}, {"rt_matricola", "99MEY000001"},
                                  {"rt_azzeramento", 13}, {"totale_rt", 0}, {"totale_server", -720}, {"differenza", 720}, {"quadra", false}}};
        d.fatture = {QJsonObject{{"numero_documento", "1/2026"}, {"data", "2026-03-05"}, {"tipo", "fattura"}, {"cliente", "Rossi Srl"},
                                 {"imponibile", 10000}, {"imposta", 2200}, {"totale", 12200}, {"stato", "consegnata"}},
                     QJsonObject{{"numero_documento", "NC1/2026"}, {"data", "2026-03-06"}, {"tipo", "nota_credito"}, {"cliente", "Rossi Srl"},
                                 {"imponibile", 1000}, {"imposta", 220}, {"totale", 1220}, {"stato", "consegnata"}}};
        d.passive = {QJsonObject{{"numero", "A55"}, {"data", "2026-03-10"}, {"tipo_documento", "TD01"}, {"fornitore_nome", "Grossista"},
                                 {"fornitore_partita_iva", "01234567890"}, {"imponibile", 50000}, {"imposta", 11000}, {"totale", 61000}}};
        d.bolli = {QJsonObject{{"anno", 2026}, {"trimestre", 1}, {"codice_tributo", "2521"}, {"importo", 400}}};

        const auto fogli = fogliCommercialista(d);
        QCOMPARE(fogli.size(), 7);
        QMap<QString, QString> voci;
        for (const auto& r : fogli[0].righe)
            voci[r.value(0)] = r.value(1);
        QCOMPARE(voci.value("Corrispettivi (vendite meno resi) €"), QStringLiteral("218,80"));   // 122+104-12,20+5
        QCOMPARE(voci.value("Corrispettivi: IVA €"), QStringLiteral("23,80"));                  // 22 + 4 - 2,20
        QCOMPARE(voci.value("  IVA 22% (lordo) €"), QStringLiteral("109,80"));
        QCOMPARE(voci.value("  Esente N2 (lordo) €"), QStringLiteral("5,00"));
        QCOMPARE(voci.value("Incassato in contanti €"), QStringLiteral("200,00"));
        QCOMPARE(voci.value("Chiusure Z che non quadrano"), QStringLiteral("1"));
        QCOMPARE(voci.value("Fatture emesse: totale €"), QStringLiteral("109,80"));             // la nota di credito toglie
        QCOMPARE(voci.value("Fatture ricevute: IVA €"), QStringLiteral("110,00"));
        QCOMPARE(voci.value("Imposta di bollo 1° trimestre (codice tributo 2521) €"), QStringLiteral("4,00"));

        // Aliquote: prima la più alta, poi le esenti, in fondo il totale
        const auto& aliquote = fogli[1];
        QCOMPARE(aliquote.righe.size(), 4);
        QCOMPARE(aliquote.righe[0].value(0), QStringLiteral("IVA 22%"));
        QCOMPARE(aliquote.righe[1].value(0), QStringLiteral("IVA 4%"));
        QCOMPARE(aliquote.righe[3], (QStringList{"Totale", "218,80", "195,00", "23,80"}));
        // Per giorno: una colonna per aliquota
        const auto& giorni = fogli[2];
        QCOMPARE(giorni.intestazioni.size(), 5);
        QCOMPARE(giorni.righe[1], (QStringList{"03/03/2026", "-7,20", "-12,20", "0,00", "5,00"}));

        // Aprile non chiude il trimestre: niente bollo
        d.mese = QDate(2026, 4, 1);
        const auto aprile = fogliCommercialista(d);
        for (const auto& r : aprile[0].righe)
            QVERIFY(!r.value(0).contains("bollo"));

        // Nell'Excel gli importi sono numeri e si rileggono uguali
        const auto letto = leggiXlsx(scriviXlsx(fogli));
        QVERIFY(letto);
        QCOMPARE(letto->righe.size(), fogli[0].righe.size());
        const QByteArray xlsx = scriviXlsx(fogli);
        QVERIFY(xlsx.contains("<v>218.80</v>") || xlsx.contains("<v>218.8</v>"));
    }

    void nome_file_per_aruba()
    {
        const auto a = mdr::nomeFileAruba(QStringLiteral("IT 01234567890"), false, 2026, 1);
        QCOMPARE(a, mdr::nomeFileAruba(QStringLiteral("01234567890"), false, 2026, 1));
        QVERIFY(QRegularExpression(QStringLiteral("^IT01234567890_[0-9A-Z]{5}\\.xml$")).match(a).hasMatch());
        QSet<QString> nomi;
        for (int anno : {2026, 2027, 2029, 2055})
            for (bool nota : {false, true})
                for (int n : {1, 2, 999999})
                    nomi << mdr::nomeFileAruba(QStringLiteral("01234567890"), nota, anno, n);
        QCOMPARE(nomi.size(), 24);
        for (const auto& n : std::as_const(nomi))
            QCOMPARE(n.size(), a.size());
    }

    void fatture_in_uno_zip()
    {
        // Zip compresso fatto con Python: b/IT1_a.xml (fattura), ricevuta.xml, note.txt, IT1_b.XML (fattura)
        const QByteArray zip = QByteArray::fromBase64("UEsDBBQAAAAIAAAAgV1MRC4WYAAAAHAAAAALAAAAYi9JVDFfYS54bWyzsa/IzVEoSy0qzszPs1Uy1DNQUkjNS85PycxLt1UKDXHT"
            "tVCyt7MpsHJLLCkpLUp0zUktKSnKz8tMTlSoyM3JK7YqsFUqLcqzqlCys0m0c05MSzu8wkY/0c5GH5seOwBQSwMEFAAAAAgAAACB"
            "XYi98jIVAAAAEwAAAAwAAAByaWNldnV0YS54bWyzCcpMTi0rLUl0zs8rTk3PS9S3AwBQSwMEFAAAAAgAAACBXYMW3IwDAAAAAQAA"
            "AAgAAABub3RlLnR4dKsAAFBLAwQUAAAACAAAAIFdTEQuFmAAAABwAAAACQAAAElUMV9iLlhNTLOxr8jNUShLLSrOzM+zVTLUM1BS"
            "SM1Lzk/JzEu3VQoNcdO1ULK3symwckssKSktSnTNSS0pKcrPy0xOVKjIzckrtiqwVSotyrOqULKzSbRzTkxLO7zCRj/RzkYfmx47"
            "AFBLAQIUABQAAAAIAAAAgV1MRC4WYAAAAHAAAAALAAAAAAAAAAAAAACAAQAAAABiL0lUMV9hLnhtbFBLAQIUABQAAAAIAAAAgV2I"
            "vfIyFQAAABMAAAAMAAAAAAAAAAAAAACAAYkAAAByaWNldnV0YS54bWxQSwECFAAUAAAACAAAAIFdgxbcjAMAAAABAAAACAAAAAAA"
            "AAAAAAAAgAHIAAAAbm90ZS50eHRQSwECFAAUAAAACAAAAIFdTEQuFmAAAABwAAAACQAAAAAAAAAAAAAAgAHxAAAASVQxX2IuWE1M"
            "UEsFBgAAAAAEAAQA4AAAAHgBAAAAAA==");
        QCOMPARE(mdr::fileNelloZip(zip, {QStringLiteral(".xml")}).size(), 3);
        QVERIFY(mdr::fileNelloZip(zip.left(zip.size() / 2), {QStringLiteral(".xml")}).isEmpty());
        QTemporaryDir d;
        QFile f(d.filePath(QStringLiteral("fatture.zip")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(zip);
        f.close();
        const auto r = mdr::fattureNelFile(f.fileName());
        QCOMPARE(r.size(), 2);
        QCOMPARE(r.at(0).nome, QStringLiteral("IT1_a.xml"));
        QCOMPARE(r.at(1).nome, QStringLiteral("IT1_b.XML"));
        QVERIFY(r.at(0).xml.contains(QStringLiteral("Caffè")));
        QVERIFY(mdr::fattureNelFile(d.filePath(QStringLiteral("manca.xml"))).isEmpty());
    }

    void riepilogo_consumi_openapi()
    {
        // Contatori del mese come li dà Openapi (/counters/month): invii di fatture e altre richieste
        const auto c = QJsonDocument::fromJson(R"({"credito": 18.4, "contatori": {
            "POST:test.invoice.openapi.com/IT-invoices": {"counter": 12, "paid": 0, "limit": 50},
            "GET:test.invoice.openapi.com/IT-invoices": {"counter": 30, "paid": 2, "limit": null}}})").object();
        const auto q = riepilogoConsumi(c);
        QCOMPARE(q.creditoCentesimi, 1840);
        QCOMPARE(q.invii, 12);
        QCOMPARE(q.inviiCompresi, 50);
        QCOMPARE(q.richieste, 42);
        QCOMPARE(q.pagate, 2);
        // Senza limite indicato, e senza niente letto
        const auto senza = riepilogoConsumi(QJsonDocument::fromJson(R"({"contatori": {
            "POST:invoice.openapi.com/IT-invoices": {"counter": 3, "paid": 3, "limit": null}}})").object());
        QCOMPARE(senza.inviiCompresi, -1);
        QCOMPARE(senza.creditoCentesimi, -1);
        QCOMPARE(riepilogoConsumi({}).richieste, 0);
    }

    void collegamento_openapi()
    {
        // Finto Openapi: OAuth (wallet, token) e fatture (azienda da registrare, prova del token)
        FintoServer oa;
        QString tokenTemporaneoCancellato;
        oa.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            const QByteArray basic = "Basic " + QByteArray("negozio@example.com:chiave-giusta").toBase64();
            if (r.percorso == "/credit")
                return r.intestazioni.value("authorization") == basic
                           ? FintoServer::Risposta{200, R"({"success":true,"data":{"credit":12.5}})"}
                           : FintoServer::Risposta{401, R"({"success":false,"message":"Unauthorized"})"};
            if (r.metodo == "POST" && r.percorso == "/tokens") {
                const auto c = QJsonDocument::fromJson(r.corpo).object();
                const bool fatture = c.value("scopes").toArray().first().toString().contains("IT-invoices");
                return {200, fatture ? R"({"success":true,"data":{"token":"tokenfatture0123456789","expireAt":"2027-12-17T10:00:00Z"}})"
                                     : R"({"success":true,"data":{"token":"tokentemporaneo"}})"};
            }
            if (r.metodo == "DELETE") {
                tokenTemporaneoCancellato = r.percorso;
                return {200, R"({"success":true})"};
            }
            if (r.metodo == "GET" && r.percorso == "/IT-configurations/01234567890")
                return {404, R"({"success":false,"message":"Not found"})"};
            if (r.metodo == "POST" && r.percorso == "/IT-configurations")
                return {200, R"({"success":true,"data":{"fiscal_id":"01234567890"}})"};
            if (r.metodo == "GET" && r.percorso.startsWith("/IT-invoices"))
                return r.intestazioni.value("authorization") == "Bearer tokenfatture0123456789"
                           ? FintoServer::Risposta{200, R"({"success":true,"data":[]})"}
                           : FintoServer::Risposta{401, R"({"success":false,"message":"Unauthorized"})"};
            return {404, "{}"};
        };
        mdr::CollegamentoOpenapi c({oa.url(), oa.url()});
        mdr::AziendaOpenapi az{QStringLiteral("01234567890"), QStringLiteral("Negozio Srl"), QStringLiteral("negozio@example.com"), true};

        std::optional<mdr::EsitoOpenapi> esito;
        c.accedi(QStringLiteral("negozio@example.com"), QStringLiteral("chiave-giusta"), az, [&](const mdr::EsitoOpenapi& e) { esito = e; });
        QTRY_VERIFY_WITH_TIMEOUT(esito.has_value(), 10000);
        QVERIFY2(esito->ok, qPrintable(esito->errore));
        QCOMPARE(esito->token, QStringLiteral("tokenfatture0123456789"));
        QCOMPARE(esito->creditoCentesimi, 1250);
        QCOMPARE(esito->scadenza.date(), QDate(2027, 12, 17));
        QVERIFY2(esito->avvisi.isEmpty(), qPrintable(esito->avvisi.join('\n')));
        QCOMPARE(tokenTemporaneoCancellato, QStringLiteral("/tokens/tokentemporaneo"));
        // L'azienda mancante è stata registrata con le fatture attive
        bool registrata = false;
        for (const auto& r : oa.richieste)
            if (r.metodo == "POST" && r.percorso == "/IT-configurations") {
                const auto o = QJsonDocument::fromJson(r.corpo).object();
                registrata = o.value("fiscal_id").toString() == "01234567890" && o.value("customer_invoice").toBool()
                             && o.value("supplier_invoice").toBool();
            }
        QVERIFY(registrata);

        // APIKey sbagliata: messaggio chiaro, nessun token creato
        esito.reset();
        const auto prima = oa.richieste.size();
        c.accedi(QStringLiteral("negozio@example.com"), QStringLiteral("sbagliata"), az, [&](const mdr::EsitoOpenapi& e) { esito = e; });
        QTRY_VERIFY_WITH_TIMEOUT(esito.has_value(), 10000);
        QVERIFY(!esito->ok);
        QVERIFY(esito->errore.contains(QStringLiteral("APIKey")));
        QCOMPARE(oa.richieste.size(), prima + 1);

        // Token incollato: giusto e sbagliato
        esito.reset();
        c.provaToken(QStringLiteral(" tokenfatture0123456789 "), az.partitaIva, [&](const mdr::EsitoOpenapi& e) { esito = e; });
        QTRY_VERIFY_WITH_TIMEOUT(esito.has_value(), 10000);
        QVERIFY(esito->ok);
        QCOMPARE(esito->token, QStringLiteral("tokenfatture0123456789"));
        esito.reset();
        c.provaToken(QStringLiteral("altro"), az.partitaIva, [&](const mdr::EsitoOpenapi& e) { esito = e; });
        QTRY_VERIFY_WITH_TIMEOUT(esito.has_value(), 10000);
        QVERIFY(!esito->ok);
        QVERIFY(esito->errore.contains(QStringLiteral("non accetta il token")));

        // Permessi del token: solo fatture, sul dominio giusto
        QCOMPARE(mdr::scopeFatture(QUrl(QStringLiteral("https://invoice.openapi.com"))),
                 (QStringList{"POST:invoice.openapi.com/IT-invoices", "POST:invoice.openapi.com/IT-invoices_validate",
                              "GET:invoice.openapi.com/IT-invoices"}));
    }

    void archivio_fatture_file()
    {
        const QByteArray fattura =
            "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
            "<p:FatturaElettronica xmlns:p=\"http://ivaservizi.agenziaentrate.gov.it/docs/xsd/fatture/v1.2\" versione=\"FPR12\">"
            "<FatturaElettronicaHeader>"
            "<CedentePrestatore><DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>01234567890</IdCodice></IdFiscaleIVA>"
            "<Anagrafica><Denominazione>Negozio di prova</Denominazione></Anagrafica></DatiAnagrafici></CedentePrestatore>"
            "<CessionarioCommittente><DatiAnagrafici><CodiceFiscale>RSSMRA80A01H501U</CodiceFiscale>"
            "<Anagrafica><Nome>Mario</Nome><Cognome>Citt\xE0</Cognome></Anagrafica></DatiAnagrafici></CessionarioCommittente>"
            "</FatturaElettronicaHeader><FatturaElettronicaBody>"
            "<DatiGenerali><DatiGeneraliDocumento><TipoDocumento>TD04</TipoDocumento><Divisa>EUR</Divisa><Data>2024-03-15</Data>"
            "<Numero>12/2024</Numero><ImportoTotaleDocumento>12.20</ImportoTotaleDocumento></DatiGeneraliDocumento></DatiGenerali>"
            "<DatiBeniServizi><DettaglioLinee><NumeroLinea>1</NumeroLinea><Descrizione>Detersivo &amp; ammorbidente</Descrizione>"
            "<Quantita>2.00</Quantita><PrezzoUnitario>5.00</PrezzoUnitario><PrezzoTotale>10.00</PrezzoTotale><AliquotaIVA>22.00</AliquotaIVA></DettaglioLinee>"
            "<DatiRiepilogo><AliquotaIVA>22.00</AliquotaIVA><ImponibileImporto>10.00</ImponibileImporto><Imposta>2.20</Imposta></DatiRiepilogo>"
            "</DatiBeniServizi></FatturaElettronicaBody></p:FatturaElettronica>";

        // Encoding dichiarato ISO-8859-1: la "à" arriva giusta, la dichiarazione sparisce
        const QString testo = mdr::testoXml(fattura);
        QVERIFY(testo.startsWith(QStringLiteral("<p:FatturaElettronica")));
        QVERIFY(testo.contains(QStringLiteral("Città")));
        // Dichiarato UTF-8 ma scritto in Latin-1 (succede): letto lo stesso
        QByteArray sbagliato = fattura;
        sbagliato.replace("ISO-8859-1", "UTF-8");
        QVERIFY(mdr::testoXml(sbagliato).contains(QStringLiteral("Città")));

        // p7m: DER con lunghezze definite, BER a pezzi con lunghezze indefinite, e in base64
        auto tlv = [](uchar tag, const QByteArray& c) {
            QByteArray r(1, char(tag));
            if (c.size() < 128) {
                r += char(c.size());
            } else {
                QByteArray l;
                for (qsizetype n = c.size(); n > 0; n >>= 8)
                    l.prepend(char(n & 0xff));
                r += char(0x80 | l.size());
                r += l;
            }
            return r + c;
        };
        const QByteArray oidSigned = QByteArray::fromHex("06092a864886f70d010702");
        const QByteArray oidData = QByteArray::fromHex("06092a864886f70d010701");
        const QByteArray der = tlv(0x30, oidSigned + tlv(0xa0, tlv(0x30, QByteArray::fromHex("020101") + tlv(0x31, {})
                                                                            + tlv(0x30, oidData + tlv(0xa0, tlv(0x04, fattura))))));
        QCOMPARE(mdr::xmlDaP7m(der), fattura);
        QByteArray pezzi;
        for (qsizetype i = 0; i < fattura.size(); i += 100)
            pezzi += tlv(0x04, fattura.mid(i, 100));
        const QByteArray fine("\0\0", 2);
        const QByteArray ber = QByteArray::fromHex("3080") + oidSigned + QByteArray::fromHex("a0803080") + QByteArray::fromHex("020101")
                               + tlv(0x31, {}) + QByteArray::fromHex("3080") + oidData + QByteArray::fromHex("a0802480") + pezzi
                               + fine + fine + fine + fine + fine + fine;
        QCOMPARE(mdr::xmlDaP7m(ber), fattura);
        QCOMPARE(mdr::xmlDaP7m(der.toBase64()), fattura);
        QVERIFY(mdr::xmlDaP7m("non è un p7m").isEmpty());

        QCOMPARE(mdr::xmlFatturaDaFile(QStringLiteral("IT01234567890_00001.xml.p7m"), ber), testo);
        QVERIFY(mdr::xmlFatturaDaFile(QStringLiteral("IT01234567890_00001_RC_001.xml"),
                                      "<ns2:RicevutaConsegna xmlns:ns2=\"x\"><IdentificativoSdI>1</IdentificativoSdI></ns2:RicevutaConsegna>")
                    .isEmpty());

        // Copia leggibile
        const QString html = mdr::fatturaHtml(testo);
        for (const char* atteso : {"Nota di credito n. 12/2024 del 15/03/2024", "Negozio di prova", "Mario Città",
                                   "Detersivo &amp; ammorbidente", "P.IVA IT01234567890", "12,20"})
            QVERIFY2(html.contains(QString::fromUtf8(atteso)), atteso);
        QVERIFY(mdr::fatturaHtml(QStringLiteral("<x/>")).contains(QStringLiteral("non è una fattura")));
    }

    void archivio_fatture_caricamento()
    {
        QTemporaryDir cartella;
        auto scrivi = [&](const QString& nome, const QByteArray& dati) {
            QDir().mkpath(QFileInfo(cartella.filePath(nome)).path());
            QFile f(cartella.filePath(nome));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(dati);
        };
        const QByteArray fattura = "<FatturaElettronica xmlns=\"x\"><FatturaElettronicaHeader/></FatturaElettronica>";
        scrivi(QStringLiteral("a/IT1_001.xml"), fattura);
        scrivi(QStringLiteral("a/b/IT1_002.XML"), fattura);
        scrivi(QStringLiteral("IT1_001_RC_001.xml"), "<RicevutaConsegna/>");
        scrivi(QStringLiteral("leggimi.txt"), "niente");
        QCOMPARE(mdr::fileFatture(cartella.path()).size(), 3);

        FintoServer srv;
        int chiamate = 0;
        srv.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso.contains("rpc/importa_fattura_storica")) {
                ++chiamate;
                const auto p = QJsonDocument::fromJson(r.corpo).object();
                if (p.value("p_fonte").toString() != "aruba")
                    return {400, R"({"message":"fonte sbagliata"})"};
                return {200, chiamate == 1 ? R"({"esito":"importata"})" : R"({"esito":"gia_presente"})"};
            }
            return {200, "[]"};
        };
        mdr::ClientServer c;
        c.configura(srv.url(), "K");
        c.impostaRefreshToken("R");
        mdr::DialogoArchivioFatture d(c);
        QString riepilogo;
        d.importaCartella(cartella.path(), QStringLiteral("aruba"), [&](const QString& t) { riepilogo = t; });
        QTRY_VERIFY_WITH_TIMEOUT(!riepilogo.isEmpty(), 10000);
        QCOMPARE(chiamate, 2);   // la ricevuta non arriva al server
        QVERIFY2(riepilogo.contains(QStringLiteral("Fatture caricate: 1")) && riepilogo.contains(QStringLiteral("Già presenti nell'archivio: 1"))
                     && riepilogo.contains(QStringLiteral("File saltati (non fatture): 1")),
                 qPrintable(riepilogo));
        QVERIFY(d.isEnabled());
    }

    void prima_installazione_della_gestione()
    {
        // chiavi.txt del server: si prende l'indirizzo di rete, non 127.0.0.1
        const auto chiavi = leggiChiavi(QStringLiteral("Server Mondo del Risparmio\r\nserver = http://127.0.0.1:8000\r\n"
                                                       "server = http://192.168.1.10:8000\r\nanon_key = eyJabc.def.ghi\r\n"));
        QCOMPARE(chiavi.server, QStringLiteral("http://192.168.1.10:8000"));
        QCOMPARE(chiavi.chiave, QStringLiteral("eyJabc.def.ghi"));
        QVERIFY(leggiChiavi(QStringLiteral("server = http://<indirizzo di questo PC>:8000\nanon_key = x")).server.isEmpty());

        PrimaInstallazione guida(Postazione::Gestione, Impostazioni{});
        guida.show();
        QVERIFY(!guida.findChild<QLineEdit*>("guida_terminale"));   // niente cassa e registratore
        guida.next();
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Server));
        QVERIFY(!guida.button(QWizard::NextButton)->isEnabled());   // si va avanti solo dopo la prova
        // Indirizzo senza http: si completa; nessuno risponde, la pagina resta ferma
        guida.findChild<QLineEdit*>("guida_server")->setText("127.0.0.1:1");
        guida.findChild<QLineEdit*>("guida_chiave")->setText("eyJchiave");
        guida.findChild<QPushButton*>("guida_prova_server")->click();
        auto* stato = guida.findChild<QLabel*>("guida_stato_server");
        QTRY_VERIFY_WITH_TIMEOUT(stato->text().contains("non raggiungibile"), 8000);
        QCOMPARE(guida.findChild<QLineEdit*>("guida_server")->text(), QStringLiteral("http://127.0.0.1:1"));
        QVERIFY(!guida.collegato());
        QVERIFY(!guida.button(QWizard::NextButton)->isEnabled());
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
        {
            QTest::qWait(100);   // prima si ridisegna (testi cambiati)
            guida.grab().save(cartella + "/guida_server.png");
        }

        // Solo prova: dritti al riepilogo, senza server
        guida.back();
        guida.findChild<QRadioButton*>("modo_prova")->setChecked(true);
        guida.next();
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Fine));
        QVERIFY(guida.findChild<QLabel*>("guida_riepilogo")->text().contains("Postazione di prova"));
        QVERIFY(guida.impostazioni().server.isEmpty());
    }

    void accesso_con_nome_e_pin()
    {
        // Con un server: all'apertura solo nome e PIN, le schede dopo; il token non resta nel file
        FintoServer server;
        int pinChiesti = 0;
        server.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso == QLatin1String("/mdr/presentazione"))
                return {200, R"({"servizio": "mondo-del-risparmio", "anon_key": "chiave"})"};
            if (r.percorso == QLatin1String("/auth/v1/token?grant_type=pin")) {
                ++pinChiesti;
                const auto o = QJsonDocument::fromJson(r.corpo).object();
                if (o.value("nome").toString() == QLatin1String("mario") && pinChiesti > 1)
                    return {200, R"({"access_token": "a", "expires_in": 3600, "refresh_token": "segreto-r", "user": {"email": "mario@negozio.lan", "nome": "Mario"}})"};
                return {400, R"({"error": "invalid_grant", "error_description": "Nessun utente si chiama così"})"};
            }
            if (r.percorso.endsWith(QLatin1String("/rpc/ruolo_corrente")))
                return {200, "\"magazziniere\""};
            return {200, "[]"};
        };
        Impostazioni imp;
        imp.server = server.url().toString();
        imp.apiKey = QStringLiteral("chiave");
        imp.email = QStringLiteral("mario@negozio.lan");
        imp.refreshToken = QStringLiteral("sessione-di-ieri");   // versioni fino alla 0.4.5: si entrava da soli
        const QString file = m_dir.filePath("accesso.ini");
        FinestraGestione f(*m_archivio, imp, file, QStringLiteral("test"));
        f.show();
        auto* pagina = f.findChild<QWidget*>("pagina_accesso");
        auto* schede = f.findChild<QTabWidget*>();
        auto* nome = f.findChild<QLineEdit*>("accesso_nome");
        auto* esito = f.findChild<QLabel*>("accesso_esito");
        QVERIFY(pagina->isVisible());
        QVERIFY(!schede->isVisible());
        QCOMPARE(nome->text(), QStringLiteral("mario"));   // ricordato: basta toccarlo
        QTRY_VERIFY(!server.richieste.isEmpty());
        QTest::qWait(200);
        for (const auto& r : std::as_const(server.richieste))
            QCOMPARE(r.percorso, QStringLiteral("/mdr/presentazione"));   // la sessione di ieri non si usa
        // Nessun PIN da scrivere
        QCOMPARE(pagina->findChildren<QLineEdit*>().size(), 1);
        QVERIFY(!nome->isVisible());
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            f.resize(1280, 800);
            QTest::qWait(100);
            f.grab().save(cartella + "/gestione_accesso.png");
        }
        f.findChild<QPushButton*>("accesso_persona")->click();   // il server dice di no: si resta qui
        QTRY_VERIFY(esito->isVisible());
        QCOMPARE(esito->text(), QStringLiteral("Nessun utente si chiama così"));
        QVERIFY(pagina->isVisible());

        // Giusto (con Invio): schede, sulla prima che il ruolo può usare
        QTest::keyClick(pagina, Qt::Key_Return);
        QTRY_VERIFY(schede->isVisible());
        QCOMPARE(pinChiesti, 2);
        QVERIFY(!pagina->isVisible());
        QCOMPARE(f.ruolo(), QStringLiteral("magazziniere"));
        QCOMPARE(schede->tabText(schede->currentIndex()), QStringLiteral("Articoli"));
        QTest::qWait(200);
        QCOMPARE(Impostazioni::carica(file).email, QStringLiteral("Mario"));
        QVERIFY(Impostazioni::carica(file).refreshToken.isEmpty());
        // Il nome scritto col vecchio nome utente diventa quello vero, da toccare la prossima volta
        QCOMPARE(QSettings(file, QSettings::IniFormat).value("accesso/nomi").toStringList(), QStringList{"Mario"});
        QVERIFY(schede->tabBar()->isVisible());

        // Esci: si torna ai nomi
        auto* esci = f.findChild<QPushButton*>("cambia_utente");
        QVERIFY(esci->isVisible());
        esci->click();
        QTRY_VERIFY(pagina->isVisible());
        QVERIFY(!schede->isVisible());
        QVERIFY(f.ruolo().isEmpty());

        // Impostazioni del server dall'accesso, e ritorno
        f.findChild<QPushButton*>("accesso_impostazioni")->click();
        QVERIFY(schede->isVisible());
        QCOMPARE(schede->tabText(schede->currentIndex()), QStringLiteral("Impostazioni"));
        QTest::qWait(200);
        QVERIFY(schede->isVisible());
        QVERIFY(!schede->tabBar()->isVisible());   // prima dell'accesso il menu non si vede
        f.findChild<QPushButton*>("vai_accesso")->click();
        QVERIFY(pagina->isVisible());
    }

    // PC della cassa: solo tocco, a 1024x768. Nome scritto con le lettere; poi
    // i nomi si toccano, e l'elenco lo completa l'amministratore.
    void scelta_dell_anno()
    {
        // Primo accesso: solo l'anno in corso. Il server ha vendite dal 2020: dalla volta dopo gli anni
        // sono nella schermata di accesso, e quelli passati si aprono solo da consultare.
        FintoServer server;
        QStringList chieste;
        QString ruolo = QStringLiteral("responsabile");
        server.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            chieste << r.percorso;
            if (r.percorso == QLatin1String("/mdr/presentazione"))
                return {200, R"({"servizio": "mondo-del-risparmio", "anon_key": "chiave"})"};
            if (r.percorso == QLatin1String("/auth/v1/token?grant_type=pin"))
                return {200, R"({"access_token": "a", "expires_in": 3600, "refresh_token": "r", "user": {"email": "mario@negozio.lan", "nome": "Mario"}})"};
            if (r.percorso.endsWith(QLatin1String("/rpc/ruolo_corrente")))
                return {200, "\"" + ruolo.toUtf8() + "\""};
            if (r.percorso.contains(QLatin1String("vendite?select=data_ora&")))
                return {200, R"([{"data_ora": "2020-12-16T14:43:08+01:00"}])"};
            return {200, "[]"};
        };
        const int oggi = QDate::currentDate().year();
        Impostazioni imp;
        imp.server = server.url().toString();
        imp.apiKey = QStringLiteral("chiave");
        imp.email = QStringLiteral("mario@negozio.lan");
        const QString file = m_dir.filePath("anni.ini");
        const auto entra = [](FinestraGestione& f) {
            f.findChild<QPushButton*>("accesso_persona")->click();
        };
        const auto visibili = [](FinestraGestione& f) {
            QStringList v;
            auto* s = f.findChild<QTabWidget*>();
            for (int i = 0; i < s->count(); ++i)
                if (s->isTabVisible(i))
                    v << s->tabText(i);
            return v;
        };
        {
            FinestraGestione f(*m_archivio, imp, file, QStringLiteral("test"));
            f.show();
            QVERIFY(!f.findChild<QWidget*>("accesso_anni")->isVisible());
            entra(f);
            auto* tasto = f.findChild<QPushButton*>("cambia_anno");
            QTRY_VERIFY(tasto->isVisible());
            QCOMPARE(tasto->text(), QStringLiteral("Anno %1").arg(oggi));
            QCOMPARE(tasto->menu()->actions().size(), oggi - 2020 + 1);
            QCOMPARE(f.anno(), 0);
            QVERIFY(!f.findChild<QWidget*>("avviso_anno")->isVisible());
        }
        FinestraGestione f(*m_archivio, imp, file, QStringLiteral("test"));
        f.resize(1024, 700);
        f.show();
        QVERIFY(f.findChild<QWidget*>("accesso_anni")->isVisible());
        QVERIFY(f.findChild<QPushButton*>(QStringLiteral("accesso_anno_%1").arg(oggi))->isChecked());
        QVERIFY2(f.minimumSizeHint().width() <= 1024, qPrintable(QString::number(f.minimumSizeHint().width())));
        f.findChild<QPushButton*>("accesso_anno_2023")->click();
        if (const auto c = qEnvironmentVariable("MDR_SCREENSHOT"); !c.isEmpty())
            f.grab().save(c + "/gestione_accesso_anni.png");
        chieste.clear();
        entra(f);
        QTRY_COMPARE(f.anno(), 2023);
        QVERIFY(f.findChild<QWidget*>("avviso_anno")->isVisible());
        QCOMPARE(visibili(f), QStringList({"Vendite", "Fatture", "Chiusure", "Impostazioni"}));
        auto* schede = f.findChild<QTabWidget*>();
        QCOMPARE(schede->tabText(schede->currentIndex()), QStringLiteral("Vendite"));
        QTRY_VERIFY(!chieste.filter(QStringLiteral("v_incassi?giorno=gte.2023-01-01&giorno=lte.2023-12-31")).isEmpty());
        QVERIFY(!f.findChild<QPushButton*>("nuova_fattura")->isVisibleTo(&f));
        // Si torna al lavoro normale: tutte le schede, la fattura nuova, il mese in corso
        f.findChild<QPushButton*>("torna_anno")->click();
        QCOMPARE(f.anno(), 0);
        QVERIFY(visibili(f).size() > 10);
        QTRY_VERIFY(!chieste.filter(QStringLiteral("v_incassi?giorno=gte.%1").arg(
                                        QDate(oggi, QDate::currentDate().month(), 1).toString(Qt::ISODate))).isEmpty());
        // Programma aperto la notte di Capodanno: l'anno nuovo compare da solo ed è quello in corso
        f.giornoNuovo(QDate(oggi + 1, 1, 1));
        QCOMPARE(f.findChild<QPushButton*>("cambia_anno")->text(), QStringLiteral("Anno %1").arg(oggi + 1));
        QCOMPARE(f.findChild<QPushButton*>("cambia_anno")->menu()->actions().size(), oggi + 1 - 2020 + 1);
        QVERIFY(f.findChild<QPushButton*>(QStringLiteral("accesso_anno_%1").arg(oggi + 1))->isChecked());
        QTRY_VERIFY(!chieste.filter(QStringLiteral("v_incassi?giorno=gte.%1-01-01&giorno=lte.%1-01-01").arg(oggi + 1)).isEmpty());
        f.impostaAnno(oggi);   // quello appena finito è da consultare
        QCOMPARE(f.anno(), oggi);
        QCOMPARE(visibili(f).size(), 4);
        f.giornoNuovo(QDate::currentDate());
        f.impostaAnno(0);
        // Uscendo da un anno passato si riparte da quello in corso
        f.impostaAnno(2022);
        f.findChild<QPushButton*>("cambia_utente")->click();
        QTRY_VERIFY(f.findChild<QWidget*>("pagina_accesso")->isVisible());
        QCOMPARE(f.anno(), 0);
        QVERIFY(f.findChild<QPushButton*>(QStringLiteral("accesso_anno_%1").arg(oggi))->isChecked());
        // Il magazziniere lavora solo sull'anno in corso
        ruolo = QStringLiteral("magazziniere");
        f.findChild<QPushButton*>("accesso_anno_2021")->click();
        entra(f);
        QTRY_COMPARE(f.ruolo(), ruolo);
        QCOMPARE(f.anno(), 0);
        QVERIFY(!f.findChild<QPushButton*>("cambia_anno")->isVisible());
    }

    void confronto_tra_anni()
    {
        ClientServer client;
        ConfrontoAnni c(client);
        const auto dati = QJsonDocument::fromJson(R"({"oggi": "2031-03-10", "dal": "2029-06-01",
            "mesi": [{"anno": 2029, "mese": 6, "incasso": 50000}, {"anno": 2030, "mese": 1, "incasso": 100000},
                     {"anno": 2030, "mese": 3, "incasso": 300000}, {"anno": 2030, "mese": 12, "incasso": 900000},
                     {"anno": 2031, "mese": 1, "incasso": 110000}, {"anno": 2031, "mese": 3, "incasso": 120000}],
            "finora": [{"anno": 2030, "incasso": 200000, "mese_finora": 100000}, {"anno": 2031, "incasso": 230000, "mese_finora": 120000}]})").object();
        c.mostra(dati);
        // Alla pari: fino al 10 marzo in tutti e due gli anni, non contro il 2030 intero
        const QString titolo = c.findChild<QLabel*>("confronto_titolo")->text();
        QVERIFY2(titolo.startsWith("2031: € 2300, +15% rispetto al 2030"), qPrintable(titolo));
        QVERIFY(c.findChild<QLabel*>("confronto_nota")->text().contains("fino al 10/03"));
        auto* t = c.findChild<QTableWidget*>("confronto_tabella");
        QCOMPARE(t->rowCount(), 14);
        QCOMPARE(t->item(0, 0)->text(), QStringLiteral("Fino al 10/03"));
        QCOMPARE(t->item(1, 2)->text(), QStringLiteral("13.000"));
        QCOMPARE(t->item(2, 3)->text(), QStringLiteral("+10%"));
        QCOMPARE(t->item(4, 3)->text(), QStringLiteral("+20% al 10/03"));
        QCOMPARE(t->item(13, 3)->text(), QString());   // dicembre non è ancora arrivato
        QCOMPARE(t->horizontalHeaderItem(4)->text(), QStringLiteral("2029 €"));
        QVERIFY(!c.findChild<QLabel*>("confronto_nota")->text().contains("Attenzione"));
        auto conBuco = dati;
        auto mesi = conBuco["mesi"].toArray();
        mesi.append(QJsonObject{{"anno", 2030}, {"mese", 2}, {"incasso", 5000}});
        conBuco["mesi"] = mesi;
        c.mostra(conBuco);
        QVERIFY(c.findChild<QLabel*>("confronto_nota")->text().contains("nel 2031 non ci sono vendite in febbraio"));
        // Guardando un anno passato: anni interi
        c.impostaAnno(2030);
        c.mostra(dati);
        QCOMPARE(c.findChild<QComboBox*>("confronto_con")->currentText(), QStringLiteral("2029"));
        QCOMPARE(t->rowCount(), 13);
        c.mostra(QJsonDocument::fromJson(R"({"oggi": null, "dal": null, "mesi": [], "finora": []})").object());
        QCOMPARE(t->rowCount(), 0);
    }

    void merce_ferma()
    {
        ClientServer client;
        MerceFerma m(client);
        const QString dal = QDateTime::currentDateTime().addMonths(-2).toString(Qt::ISODate);
        m.mostra(QJsonDocument::fromJson(QStringLiteral(R"({"articoli": 3, "valore": 123456, "senza_costo": 1, "storico_dal": "%1",
            "righe": [{"codice": "77", "descrizione": "Vaso", "giacenza": 2000, "valore": 1000, "prezzo_vendita": 900,
                       "ultima_vendita": null, "ultimo_carico": null}]})").arg(dal).toUtf8()).object());
        QCOMPARE(m.findChild<QLabel*>("ferma_riepilogo")->text(), QStringLiteral("3 articoli fermi — € 1.234,56 al costo"));
        const QString nota = m.findChild<QLabel*>("ferma_nota")->text();
        QVERIFY2(nota.contains("1 senza costo") && nota.contains("cominciano solo dal") && nota.contains("primi 1"), qPrintable(nota));
        auto* t = m.findChild<TabellaServer*>("merce_ferma");
        QCOMPARE(t->tabella()->item(0, 5)->text(), QStringLiteral("mai"));
        QSignalSpy apri(&m, &MerceFerma::articoloRichiesto);
        emit t->attivata(t->righe().first().toObject());
        QCOMPARE(apri.first().first().toString(), QStringLiteral("77"));
    }

    void guadagno_vendite()
    {
        ClientServer client;
        GuadagnoVendite g(client);
        g.mostra(QJsonDocument::fromJson(R"({"totale": {"netto": 200000, "costo": 120050, "guadagno": 79950, "senza_costo": 36600},
            "in_perdita": {"articoli": 1, "importo": 50},
            "mesi": [{"mese": "2026-01-01", "netto": 100000, "costo": 60000, "guadagno": 40000, "senza_costo": 0},
                     {"mese": "2026-02-01", "netto": 100000, "costo": 60050, "guadagno": 39950, "senza_costo": 36600}],
            "reparti": [{"numero_reparto": 1, "descrizione": "CASA", "netto": 200000, "costo": 120050, "guadagno": 79950, "senza_costo": 36600}],
            "articoli": [{"codice": "7", "descrizione": "Vaso", "quantita": 2000, "netto": 1000, "costo": 400, "guadagno": 600, "margine_bp": 6000}],
            "scarsi": [{"codice": "8", "descrizione": "Tazza", "quantita": 1000, "netto": 100, "costo": 150, "guadagno": -50, "margine_bp": -5000}]})").object());
        QCOMPARE(g.findChild<QLabel*>("guadagno_riepilogo")->text(), QStringLiteral("Guadagno € 799,50, il 40,0% del venduto senza IVA"));
        QVERIFY(g.findChild<QLabel*>("guadagno_nota")->text().contains("366,00 di vendite sono fuori dal conto"));
        QVERIFY(g.findChild<QLabel*>("guadagno_nota")->text().contains("1 articolo venduto sotto costo, per € 0,50"));
        auto* articoli = g.findChild<TabellaServer*>("guadagno_articoli");
        auto* gruppi = g.findChild<TabellaServer*>("guadagno_gruppi");
        auto* vista = g.findChild<QComboBox*>("guadagno_vista");
        QCOMPARE(articoli->tabella()->item(0, 6)->text(), QStringLiteral("60,0%"));
        QSignalSpy apri(&g, &GuadagnoVendite::articoloRichiesto);
        vista->setCurrentIndex(1);
        emit articoli->attivata(articoli->righe().first().toObject());
        QCOMPARE(apri.first().first().toString(), QStringLiteral("8"));
        vista->setCurrentIndex(2);
        QVERIFY(articoli->isHidden() && !gruppi->isHidden());
        QCOMPARE(gruppi->tabella()->item(0, 0)->text(), QStringLiteral("1 — CASA"));
        vista->setCurrentIndex(3);
        QCOMPARE(gruppi->tabella()->item(1, 0)->text(), QStringLiteral("Febbraio 2026"));
        QCOMPARE(g.findChild<GraficoBarre*>("guadagno_grafico")->valori(), (QList<qint64>{40000, 39950}));
    }

    void andamento_articolo()
    {
        ClientServer client;
        AndamentoArticolo a(client);
        a.mostra(QJsonDocument::fromJson(R"({"mesi": [{"mese": "2026-01-01", "quantita": 12000}, {"mese": "2026-02-01", "quantita": 500}],
            "anni": [{"anno": 2026, "quantita": 12500, "totale": 5000, "guadagno": null}],
            "arrivi": [{"data_ora": "2026-02-03T10:00:00+00:00", "quantita": 24000, "costo_unitario": 120, "fornitore": "Rossi & C"}]})").object());
        QCOMPARE(a.findChild<QLabel*>("andamento_titolo")->text(), QStringLiteral("Ultimi 12 mesi: <b>12,500</b> venduti"));
        QCOMPARE(a.findChild<GraficoBarre*>("andamento_grafico")->valori(), (QList<qint64>{1200, 50}));   // pezzi × 100
        QCOMPARE(a.findChild<QLabel*>("andamento_arrivi")->text(), QStringLiteral("Ultimi arrivi: 03/02/26: 24 a € 1,20 Rossi &amp; C"));
        const QString anni = a.findChild<QLabel*>("andamento_anni")->text();
        QVERIFY2(anni.contains("€ 50,00") && anni.contains("—"), qPrintable(anni));   // senza costo: niente guadagno
        a.mostra({});
        QVERIFY(a.findChild<QLabel*>("andamento_titolo")->text().startsWith("Nessuna vendita"));
    }

    void giacenze_sotto_zero()
    {
        FintoServer server;
        QList<QJsonObject> conte;
        server.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso.contains("rettifica_inventario")) {
                conte << QJsonDocument::fromJson(r.corpo).object();
                return {200, "5000"};
            }
            return {200, R"({"access_token": "a", "expires_in": 3600, "refresh_token": "r"})"};
        };
        ClientServer client;
        client.configura(server.url(), "chiave");
        client.impostaRefreshToken("r");
        DialogoGiacenze d(client);
        d.mostra(QJsonDocument::fromJson(R"({"articoli": 3, "righe": [
            {"id": "a1", "codice": "1", "descrizione": "Pile", "unita": "PZ", "giacenza": -5000, "venduto_anno": 90000, "barcode": []},
            {"id": "a2", "codice": "2", "descrizione": "Nastro", "unita": "PZ", "giacenza": -1000, "venduto_anno": 50000, "barcode": []},
            {"id": "a3", "codice": "3", "descrizione": "Corda", "unita": "MT", "giacenza": -2000, "venduto_anno": 0, "barcode": ["8001234567890"]}]})").object());
        auto* contati = d.findChild<QLineEdit*>("giacenze_contati");
        auto* articolo = d.findChild<QLabel*>("giacenze_articolo");
        auto* esito = d.findChild<QLabel*>("giacenze_esito");
        const auto scrivi = [&](const QString& testo) {
            contati->setText(testo);
            QTest::keyClick(contati, Qt::Key_Return);
        };
        QCOMPARE(articolo->text(), QStringLiteral("Pile — nel programma -5"));
        // Vuoto, negativo o mezzo pezzo: non si registra niente
        for (const auto* t : {"", "-3", "2,5"})
            scrivi(QString::fromLatin1(t));
        QTest::qWait(100);
        QVERIFY(conte.isEmpty());
        scrivi("0");
        QTRY_COMPARE(conte.size(), 1);
        QCOMPARE(conte[0].value("p_articolo_id").toString(), QStringLiteral("a1"));
        QCOMPARE(conte[0].value("p_quantita_contata").toInteger(-1), 0);
        QTRY_COMPARE(articolo->text(), QStringLiteral("Nastro — nel programma -1"));
        QVERIFY(contati->text().isEmpty());
        QCOMPARE(esito->text(), QStringLiteral("Registrato: Pile, da -5 a 0"));
        QVERIFY(d.findChild<QLabel*>("giacenze_conteggio")->text().startsWith("2 articoli"));
        // Il lettore col cursore nei pezzi sceglie l'articolo, non diventa una quantità
        scrivi("8001234567890");
        QCOMPARE(articolo->text(), QStringLiteral("Corda — nel programma -2"));
        QCOMPARE(conte.size(), 1);
        scrivi("2,5");
        QTRY_COMPARE(conte.size(), 2);
        QCOMPARE(conte[1].value("p_quantita_contata").toInteger(), 2500);
        QTRY_VERIFY(articolo->text().startsWith("Nastro"));
        // Numero sbagliato: si rifà l'ultima
        d.findChild<QPushButton*>("giacenze_rifai")->click();
        QCOMPARE(articolo->text(), QStringLiteral("Corda — nel programma 2,500"));
        scrivi("3");
        QTRY_COMPARE(conte.size(), 3);
        QCOMPARE(conte[2].value("p_articolo_id").toString(), QStringLiteral("a3"));
        QTRY_VERIFY(articolo->text().startsWith("Nastro"));
        QVERIFY(d.findChild<QLabel*>("giacenze_conteggio")->text().startsWith("1 articolo"));
    }

    void cerca_ovunque()
    {
        const QDate oggi(2026, 12, 29);
        QCOMPARE(CercaOvunque::giornoScritto("12/03/2025", oggi), QDate(2025, 3, 12));
        QCOMPARE(CercaOvunque::giornoScritto("12.3.25", oggi), QDate(2025, 3, 12));
        QCOMPARE(CercaOvunque::giornoScritto("31/12", oggi), QDate(2025, 12, 31));   // l'ultimo passato
        QVERIFY(!CercaOvunque::giornoScritto("42-8", oggi).isValid());    // scontrino
        QVERIFY(!CercaOvunque::giornoScritto("12.50", oggi).isValid());   // importo
        QVERIFY(!CercaOvunque::giornoScritto("31/02/2025", oggi).isValid());

        FintoServer server;
        QStringList chieste;
        server.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso.contains("cerca_ovunque")) {
                chieste << QJsonDocument::fromJson(r.corpo).object().value("p_testo").toString();
                return {200, R"({"articoli": [{"id": "a1", "codice": "2001", "descrizione": "Pasta", "prezzo_vendita": 89, "giacenza": 58000, "attivo": true}],
                                 "clienti": [{"id": "c1", "nome_completo": "Pastori Ugo"}], "fornitori": [], "fatture": [], "scontrini": []})"};
            }
            return {200, R"({"access_token": "a", "expires_in": 3600, "refresh_token": "r"})"};
        };
        ClientServer client;
        client.configura(server.url(), "chiave");
        client.impostaRefreshToken("r");
        QWidget finestra;
        finestra.resize(900, 600);
        auto* l = new QVBoxLayout(&finestra);
        auto* cerca = new CercaOvunque(client, &finestra, &finestra);
        l->addWidget(cerca);
        l->addStretch();
        finestra.show();
        finestra.activateWindow();
        QSignalSpy scelto(cerca, &CercaOvunque::scelto);
        auto* casella = cerca->findChild<QLineEdit*>("cerca_ovunque");
        auto* lista = finestra.findChild<QListWidget*>("cerca_risultati");
        casella->setFocus();
        QTest::keyClicks(casella, "past");
        QTRY_VERIFY(lista->isVisible());
        QCOMPARE(chieste, QStringList("past"));   // una domanda sola, non una per lettera
        QCOMPARE(lista->count(), 4);              // due titoli e due risultati
        QTest::keyClick(casella, Qt::Key_Down);
        QTest::keyClick(casella, Qt::Key_Return);
        QCOMPARE(scelto.size(), 1);
        QCOMPARE(scelto.first()[0].toString(), QStringLiteral("cliente"));
        QVERIFY(!lista->isVisible() && casella->text().isEmpty());
        // Lettore di barcode: Invio prima della risposta apre il primo trovato
        QTest::keyClicks(casella, "8001234567890");
        QTest::keyClick(casella, Qt::Key_Return);
        QTRY_COMPARE(scelto.size(), 2);
        QCOMPARE(scelto.last()[0].toString(), QStringLiteral("articolo"));
        QTest::keyClicks(casella, "12/03/2025");
        QTest::keyClick(casella, Qt::Key_Return);
        QCOMPARE(scelto.last()[0].toString(), QStringLiteral("giorno"));
        QTest::keyClicks(casella, "pa");
        QTest::keyClick(casella, Qt::Key_Escape);
        QVERIFY(casella->text().isEmpty());
    }

    void accesso_solo_col_tocco()
    {
        FintoServer server;
        QStringList chiesti;
        server.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso == QLatin1String("/mdr/presentazione"))
                return {200, R"({"servizio": "mondo-del-risparmio", "anon_key": "chiave"})"};
            if (r.percorso == QLatin1String("/auth/v1/token?grant_type=pin")) {
                const QString nome = QJsonDocument::fromJson(r.corpo).object().value("nome").toString();
                chiesti << nome;
                return {200, QStringLiteral(R"({"access_token": "a", "expires_in": 3600, "refresh_token": "r", "user": {"nome": "%1"}})").arg(nome).toUtf8()};
            }
            if (r.percorso.endsWith(QLatin1String("/rpc/ruolo_corrente")))
                return {200, "\"amministratore\""};
            if (r.percorso.contains(QLatin1String("/operatori")))
                return {200, R"([
                    {"id": "1", "nome": "Anna Maria", "ruolo": "amministratore", "attivo": true},
                    {"id": "2", "nome": "Luca", "ruolo": "magazziniere", "attivo": true},
                    {"id": "3", "nome": "Sara", "ruolo": "cassiere", "attivo": true},
                    {"id": "4", "nome": "Via", "ruolo": "responsabile", "attivo": false}])"};
            return {200, "[]"};
        };
        Impostazioni imp;
        imp.server = server.url().toString();
        imp.apiKey = QStringLiteral("chiave");
        const QString file = m_dir.filePath("tocco.ini");
        const auto premi = [](QWidget& f, const QString& nome) {
            auto* b = f.findChild<QPushButton*>(nome);
            QVERIFY2(b && b->isVisible() && b->isEnabled(), qPrintable(nome));
            QTest::mouseClick(b, Qt::LeftButton);
        };
        const auto foto = [](QWidget& f, const QString& nome) {
            if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
                QTest::qWait(100);
                f.grab().save(cartella + "/tocco_" + nome + ".png");
            }
        };
        {
            FinestraGestione f(*m_archivio, imp, file, QStringLiteral("test"));
            f.resize(1024, 700);   // schermo del POS meno la barra di Windows e il titolo
            f.show();
            QVERIFY(!f.findChild<QPushButton*>("accesso_indietro")->isVisible());   // nessun nome a cui tornare
            for (const auto* l : {"A", "N", "N", "A", "spazio", "M", "A", "R", "I", "A"})
                premi(f, QStringLiteral("lettera_") + l);
            QCOMPARE(f.findChild<QLineEdit*>("accesso_nome")->text(), QStringLiteral("Anna Maria"));
            foto(f, "nome");
            auto* pagina = f.findChild<QWidget*>("pagina_accesso");
            QVERIFY(pagina->minimumSizeHint().width() <= 1024 && pagina->minimumSizeHint().height() <= 640);
            premi(f, "accesso_avanti");
            QTRY_COMPARE(f.ruolo(), QStringLiteral("amministratore"));
            QCOMPARE(chiesti, QStringList{"Anna Maria"});
            // Senza cassieri (non entrano in gestione) né chi è disattivato
            QTRY_COMPARE(QSettings(file, QSettings::IniFormat).value("accesso/nomi").toStringList(), (QStringList{"Anna Maria", "Luca"}));
        }
        FinestraGestione f(*m_archivio, Impostazioni::carica(file), file, QStringLiteral("test"));
        f.resize(1024, 700);
        f.show();
        const auto nomi = f.findChildren<QPushButton*>("accesso_persona");
        QCOMPARE(nomi.size(), 2);
        QVERIFY(nomi[0]->isChecked() && !nomi[1]->isChecked());   // l'ultimo che è entrato è già scelto
        foto(f, "nomi");
        QTest::mouseClick(nomi[1], Qt::LeftButton);   // un tocco solo
        QTRY_COMPARE(chiesti.value(1), QStringLiteral("Luca"));
    }

    void accesso_mentre_il_server_si_avvia()
    {
        FintoServer server;
        bool acceso = false;
        server.gestore = [&](const FintoServer::Richiesta& r) -> FintoServer::Risposta {
            if (r.percorso == QLatin1String("/mdr/presentazione"))
                return acceso ? FintoServer::Risposta{200, R"({"servizio": "mondo-del-risparmio", "anon_key": "chiave"})"}
                              : FintoServer::Risposta{502, "{}"};
            return {404, R"({"message": "Not Found"})"};   // server fino alla 0.4.5: niente accesso col nome
        };
        Impostazioni imp;
        imp.server = server.url().toString();
        imp.apiKey = QStringLiteral("chiave");
        FinestraGestione f(*m_archivio, imp, m_dir.filePath("avvio.ini"), QStringLiteral("test"));
        f.show();
        f.attendiServer();
        auto* stato = f.findChild<QLabel*>("accesso_server");
        auto* entra = f.findChild<QPushButton*>("accesso_avanti");
        QTRY_VERIFY(stato->text().contains("si sta avviando"));
        f.findChild<QLineEdit*>("accesso_nome")->setText("mario");
        QVERIFY(!entra->isEnabled());
        acceso = true;
        QTRY_VERIFY_WITH_TIMEOUT(entra->isEnabled(), 8000);   // da solo, senza premere niente
        QVERIFY(!stato->isVisible());
        entra->click();
        QTRY_VERIFY(f.findChild<QLabel*>("accesso_esito")->text().contains("versione vecchia"));
    }

    void server_locale_assente_non_si_avvia()
    {
        // PC senza server del negozio: l'attività pianificata non c'è, l'esito è "non avviato"
        // (una volta sola) e la gestione resta com'è.
        int esiti = 0;
        bool avviato = true;
        avviaServerLocale(m_finestra.get(), [&](bool a) {
            ++esiti;
            avviato = a;
        }, QStringLiteral("MDR attivita inesistente %1").arg(QUuid::createUuid().toString(QUuid::Id128)));
        QTRY_COMPARE_WITH_TIMEOUT(esiti, 1, 15000);
        QVERIFY(!avviato);
        QTest::qWait(200);
        QCOMPARE(esiti, 1);
        m_finestra->attendiServer();   // senza server configurato non c'è niente da aspettare
        QVERIFY(m_finestra->ruolo().isEmpty());
    }
};

QTEST_MAIN(TestGestione)
#include "test_gestione.moc"
