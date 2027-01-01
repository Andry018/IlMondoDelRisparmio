// Prova di mdr-gestione contro il server di sviluppo (strumenti/server-sviluppo/avvia.ps1).
// Si salta se MDR_SERVER_SVILUPPO non è impostata, es.:
//   $env:MDR_SERVER_SVILUPPO = "http://127.0.0.1:8000"
//   $env:MDR_CHIAVE_SVILUPPO = (chiave in %LOCALAPPDATA%\Mondo del Risparmio\server-sviluppo\chiavi.txt)
// Con MDR_SCREENSHOT=cartella salva un'immagine di ogni scheda a 1280x800 (monitor normale).

#include "dialogoaruba.h"
#include "vistafatture.h"
#include "collegamentocassa.h"
#include "core/quantita.h"
#include "core/promozioni.h"
#include "dialoginventari.h"
#include "vistapromozioni.h"
#include "riepilogocommercialista.h"
#include "primainstallazione.h"
#include "stile.h"
#include "dimostrativi.h"
#include "finestragestione.h"
#include "locale/archiviolocale.h"
#include "locale/clientserver.h"
#include "tabellaserver.h"

#include "gestione/dialogovariazioni.h"
#include "gestione/vistareport.h"
#include "gestione/vistamagazzino.h"
#include <QCheckBox>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextBrowser>
#include <QCheckBox>
#include <QApplication>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QTime>
#include <QTimer>

#include <algorithm>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QRadioButton>
#include <QPushButton>
#include <QRadioButton>

#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>

using namespace mdr;

static QSize misuraFinestra()
{
    const auto misura = qEnvironmentVariable("MDR_FINESTRA", "1280x800").split(QLatin1Char('x'));
    return {misura.value(0).toInt(), misura.value(1).toInt()};
}

class TestGestioneServer : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<ArchivioLocale> m_archivio;
    std::unique_ptr<FinestraGestione> m_finestra;

    int m_righeScontrino = 0;
    QTabWidget* schede() { return m_finestra->findChild<QTabWidget*>(); }

    void apri(const QString& email)
    {
        const auto server = qEnvironmentVariable("MDR_SERVER_SVILUPPO");
        m_archivio = std::make_unique<ArchivioLocale>(QStringLiteral(":memory:"));
        QVERIFY(m_archivio->apri());
        Impostazioni imp;
        imp.server = server;
        imp.apiKey = qEnvironmentVariable("MDR_CHIAVE_SVILUPPO");
        m_finestra = std::make_unique<FinestraGestione>(*m_archivio, imp, m_dir.filePath(email + ".ini"),
                                                        QStringLiteral("prova"));
        // Monitor normale; MDR_FINESTRA=1024x700 per vederla sullo schermo della cassa
        m_finestra->resize(misuraFinestra());
        m_finestra->show();
        QSignalSpy verificato(m_finestra.get(), &FinestraGestione::accessoVerificato);
        m_finestra->findChild<ClientServer*>()->accedi(email, QStringLiteral("prova"));
        QTRY_VERIFY_WITH_TIMEOUT(!verificato.isEmpty() && !m_finestra->ruolo().isEmpty(), 10000);
    }

    // Il titolo può avere accanto il numero degli avvisi, se sono già arrivati: "Magazzino (2)".
    bool seScheda(int i, const QString& titolo)
    {
        const auto testo = schede()->tabText(i);
        return testo == titolo || testo.startsWith(titolo + QStringLiteral(" ("));
    }

    bool abilitata(const QString& titolo)
    {
        for (int i = 0; i < schede()->count(); ++i)
            if (seScheda(i, titolo))
                return schede()->isTabEnabled(i);
        return false;
    }

    // Apre la scheda e aspetta che le sue tabelle abbiano finito di caricare.
    QList<TabellaServer*> vai(const QString& titolo)
    {
        for (int i = 0; i < schede()->count(); ++i)
            if (seScheda(i, titolo))
                schede()->setCurrentIndex(i);
        auto tabelle = schede()->currentWidget()->findChildren<TabellaServer*>();
        QTest::qWait(1500);
        return tabelle;
    }

    void foto(const QString& nome)
    {
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        if (!cartella.isEmpty())
            m_finestra->grab().save(cartella + "/gestione_" + nome + ".png");
    }

    QTemporaryDir m_impostazioni;

private slots:
    void initTestCase()
    {
        // Le impostazioni in una cartella della prova, non nel registro di chi la lancia
        QApplication::setOrganizationName(QStringLiteral("Prova MDR"));
        QApplication::setApplicationName(QStringLiteral("prova-gestione"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_impostazioni.path());
        // Per le immagini il font di sistema di Windows (vedi test_cassa).
        if (!qEnvironmentVariableIsEmpty("MDR_SCREENSHOT")) {
            QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
            QApplication::setStyle(QStringLiteral("Fusion"));
            // come main.cpp di mdr-gestione; MDR_TEMA=blu_notte per guardare un altro stile
            applicaStile(temaDaChiave(qEnvironmentVariable("MDR_TEMA")));
        }
    }

    // QSKIP qui salta il test intero (in una funzione di aiuto salterebbe solo quella).
    void init()
    {
        if (qEnvironmentVariable("MDR_SERVER_SVILUPPO").isEmpty())
            QSKIP("MDR_SERVER_SVILUPPO non impostata: avviare strumenti/server-sviluppo/avvia.ps1");
    }

    void cleanup()
    {
        m_finestra.reset();
        m_archivio.reset();
    }

    void inventario_dalla_gestione()
    {
        // Inventario completo dalla gestione: apri, conta (si aggiunge e si sostituisce), chiudi.
        apri(QStringLiteral("responsabile@negozio.lan"));
        auto* client = m_finestra->findChild<ClientServer*>();
        DialogoInventari d(*client, m_finestra.get());
        d.show();
        auto* nuovo = d.findChild<QPushButton*>("nuovo_inventario");
        QTest::qWait(1500);   // elenco degli inventari letto dal server
        if (!nuovo->isEnabled())
            QSKIP("C'è già un inventario aperto sul server di sviluppo: ricrearlo con avvia.ps1 -Nuovo");

        // La finestra "Nuovo inventario" è modale: la si conferma appena compare (tutto il negozio)
        QTimer::singleShot(300, [] {
            if (auto* m = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                m->accept();
        });
        nuovo->click();
        auto* chiudi = d.findChild<QPushButton*>("chiudi_inventario");
        QTRY_VERIFY_WITH_TIMEOUT(chiudi->isEnabled(), 5000);

        auto conta = [&](const QString& codice, const QString& quantita, bool inTutto) {
            auto* c = d.findChild<QLineEdit*>("conta_codice");
            c->setText(codice);
            QTest::keyClick(c, Qt::Key_Return);
            QTRY_VERIFY_WITH_TIMEOUT(d.focusWidget() == d.findChild<QLineEdit*>("conta_quantita"), 5000);
            auto* correggi = d.findChild<QPushButton*>("conta_in_tutto");
            if (inTutto)
                QTRY_VERIFY_WITH_TIMEOUT(correggi->isVisible() && correggi->isEnabled(), 5000);
            d.findChild<QLineEdit*>("conta_quantita")->setText(quantita);
            if (inTutto)
                correggi->click();
            else
                d.findChild<QPushButton*>("registra_conta")->click();
            QTRY_VERIFY_WITH_TIMEOUT(d.focusWidget() == c, 5000);
        };
        conta(QStringLiteral("1001"), QStringLiteral("2"), false);
        conta(QStringLiteral("8000000000019"), QStringLiteral("3"), false);   // stesso articolo dal barcode: si somma
        QVERIFY(d.findChild<QLabel*>("esito_conta")->text().contains("contati in tutto 5"));
        auto* righe = d.findChild<TabellaServer*>("righe_inventario");
        QTRY_VERIFY_WITH_TIMEOUT(righe->righe().size() == 1
                                     && righe->righe().first().toObject().value("contato").toInteger() == 5000, 5000);

        // La pistola: un codice letto con il cursore sulla quantità non diventa milioni di pezzi
        auto* codice = d.findChild<QLineEdit*>("conta_codice");
        auto* quanti = d.findChild<QLineEdit*>("conta_quantita");
        auto* esito = d.findChild<QLabel*>("esito_conta");
        auto letti = [&] { return righe->righe().isEmpty() ? -1 : righe->righe().first().toObject().value("contato").toInteger(); };
        QTest::keyClicks(codice, "1001");
        QTest::keyClick(codice, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(d.focusWidget() == quanti, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(d.findChild<QLabel*>("conta_gia")->text().contains(QStringLiteral("Già contato: 5 pz")), 5000);
        QTest::keyClicks(quanti, "8000000000026");
        QTest::keyClick(quanti, Qt::Key_Return);
        QVERIFY2(esito->text().contains("Prima scrivi"), qPrintable(esito->text()));
        QVERIFY(quanti->text().isEmpty());
        // Anche un codice corto, riconosciuto dalla velocità; il numero scritto prima resta
        QTest::keyClicks(quanti, "4");
        QTest::qWait(120);
        QTest::keyClicks(quanti, "10021");
        QTest::keyClick(quanti, Qt::Key_Return);
        QVERIFY2(esito->text().contains("Prima conferma"), qPrintable(esito->text()));
        QCOMPARE(quanti->text(), QStringLiteral("4"));
        // Doppio Invio: conta una volta sola (5 + 4)
        QTest::keyClick(quanti, Qt::Key_Return);
        QTest::keyClick(quanti, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(esito->text().contains("contati in tutto 9"), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(letti() == 9000, 5000);
        // Togliere l'ultima
        d.findChild<QPushButton*>("togli_conta")->click();
        QTRY_VERIFY_WITH_TIMEOUT(letti() == 5000, 5000);
        // Una lettura, un pezzo: anche più in fretta di quanto risponde il server
        d.findChild<QCheckBox*>("conta_uno")->setChecked(true);
        for (const char* c : {"8000000000019", "8000000000019", "99999999", "8000000000019", "99999999"}) {
            codice->setText(c);
            QTest::keyClick(codice, Qt::Key_Return);
        }
        QTRY_VERIFY_WITH_TIMEOUT(letti() == 8000, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(d.findChild<QLabel*>("conta_da_sistemare")->text().contains("99999999 (2 volte)"), 5000);
        d.findChild<QCheckBox*>("conta_uno")->setChecked(false);
        // Scatole per pezzi
        conta(QStringLiteral("1001"), QStringLiteral("3x12"), false);
        QTRY_VERIFY_WITH_TIMEOUT(letti() == 44000, 5000);
        // Una conta fatta dal palmare (senza ubicazione): "In tutto sono questi" corregge anche quella
        const auto riga = righe->righe().first().toObject();
        bool dalPalmare = false;
        client->rpc(QStringLiteral("registra_conta"),
                    {{"p", QJsonObject{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                       {"articolo_id", riga.value("articolo_id")}, {"quantita", 7000}}}},
                    [&dalPalmare](const RispostaServer& r) { dalPalmare = r.ok(); });
        QTRY_VERIFY_WITH_TIMEOUT(dalPalmare, 5000);

        // Correzione ("In tutto sono questi") con la giacenza teorica: la chiusura non cambia il magazzino e
        // gli altri test (sotto scorta) restano validi.
        const qint64 teorica = righe->righe().first().toObject().value("giacenza_teorica").toInteger();
        if (teorica < 0)
            QSKIP("Giacenza negativa dell'articolo 1001: ricreare il server con -Nuovo");
        const QString testo = Quantita::fromMillesimi(teorica).toString();
        conta(QStringLiteral("1001"), testo, true);
        QVERIFY(esito->text().contains("corretto"));
        QTRY_VERIFY_WITH_TIMEOUT(letti() == teorica, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(righe->righe().first().toObject().value("differenza").toInteger() == 0, 5000);
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            conta(QStringLiteral("1002"), QStringLiteral("1"), false);   // una riga con differenza (cambia il magazzino)
            QTest::qWait(800);
            codice->setText(QStringLiteral("1002"));
            QTest::keyClick(codice, Qt::Key_Return);
            QTRY_VERIFY_WITH_TIMEOUT(!d.findChild<QLabel*>("conta_gia")->text().isEmpty(), 5000);
            quanti->setText(QStringLiteral("12"));
            QTest::qWait(800);
            d.grab().save(cartella + "/gestione_inventari.png");
        }

        // Chiusura senza azzerare: la conferma e poi il riepilogo sono QMessageBox modali, chiuse
        // appena compaiono (Sì sulla conferma, OK sul riepilogo).
        QStringList finestre;
        QTimer risponditore;
        risponditore.setInterval(100);
        connect(&risponditore, &QTimer::timeout, [&finestre] {
            auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!m)
                return;
            finestre << m->windowTitle();
            if (auto* si = m->button(QMessageBox::Yes))
                si->click();
            else
                m->accept();
        });
        risponditore.start();
        chiudi->click();
        QTRY_VERIFY_WITH_TIMEOUT(!chiudi->isEnabled() && d.findChild<QLabel*>("stato_inventario")->text().contains("Chiuso"), 8000);
        risponditore.stop();
        QCOMPARE(finestre, (QStringList{"Chiudi inventario", "Inventario chiuso"}));
        QVERIFY(d.findChild<QPushButton*>("nuovo_inventario")->isEnabled());
    }

    // Etichette: i prodotti letti uno dietro l'altro, anche più in fretta di quanto risponde il server
    void etichette_passando_i_prodotti()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        auto* lettore = m_finestra->findChild<QLineEdit*>("etichette_lettore");
        auto* tabella = m_finestra->findChild<QTableWidget*>("etichette_lette");
        QVERIFY(lettore && tabella);
        for (const char* codice : {"1001", "8000000000019", "99999999", "1002", "2001"}) {   // i primi due: stesso prodotto
            lettore->setText(codice);
            QTest::keyClick(lettore, Qt::Key_Return);
            QVERIFY(lettore->text().isEmpty());
        }
        QTRY_COMPARE_WITH_TIMEOUT(tabella->rowCount(), 3, 8000);
        QCOMPARE(tabella->item(0, 2)->text(), QStringLiteral("8000000000019"));   // letto il codice: il barcode arriva dal server
        QCOMPARE(qobject_cast<QSpinBox*>(tabella->cellWidget(0, 3))->value(), 2);
        QVERIFY(m_finestra->findChild<QLabel*>("etichette_conto")->text().startsWith("4 su 24"));
        lettore->setText("99999999");
        QTest::keyClick(lettore, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(m_finestra->findChild<QLabel*>("etichette_esito")->text().contains("non trovato"), 5000);
    }

    void promozione_dalla_gestione_alla_cassa()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        auto* client = m_finestra->findChild<ClientServer*>();
        DialogoPromozione d(*client, {}, {}, m_finestra.get());
        d.show();
        d.findChild<QLineEdit*>("promo_nome")->setText(QStringLiteral("Prova 3x2 %1").arg(QTime::currentTime().toString("HHmmss")));
        d.findChild<QComboBox*>("promo_tipo")->setCurrentIndex(2);   // prendi N paghi M
        auto* codice = d.findChild<QLineEdit*>("promo_codice");
        codice->setText(QStringLiteral("1001"));
        QTest::keyClick(codice, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(d.numeroArticoli(), 1, 5000);
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            codice->setText(QStringLiteral("1002"));
            QTest::keyClick(codice, Qt::Key_Return);
            QTRY_COMPARE_WITH_TIMEOUT(d.numeroArticoli(), 2, 5000);
            QTest::qWait(300);
            d.grab().save(cartella + "/gestione_promozione.png");
        }
        const QString id = d.dati().value("id").toString();
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        QTRY_COMPARE_WITH_TIMEOUT(d.result(), int(QDialog::Accepted), 5000);

        // La scheda la mostra in corso, con il numero sulla linguetta
        vai(QStringLiteral("Promozioni"));
        auto* elenco = m_finestra->findChild<TabellaServer*>("promozioni");
        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(elenco->righe().begin(), elenco->righe().end(), [&](const QJsonValue& v) {
            return v.toObject().value("id").toString() == id && v.toObject().value("stato").toString() == QLatin1String("in corso");
        }), 5000);
        foto(QStringLiteral("promozioni"));

        // E la cassa la scarica (stessa vista della sincronizzazione)
        bool letta = false;
        client->leggi(QStringLiteral("v_promozioni_cassa?id=eq.") + id, [&letta](const RispostaServer& r) {
            const auto righe = r.json().array();
            if (r.ok() && righe.size() == 1) {
                const auto p = Promozione::daJson(righe.first().toObject());
                letta = p && p->tipo == Promozione::Tipo::PrendiPaghi && !p->articoli.isEmpty();
            }
        });
        QTRY_VERIFY_WITH_TIMEOUT(letta, 5000);

        // Eliminata: sparisce
        bool tolta = false;
        client->rpc(QStringLiteral("elimina_promozione"), {{"p_id", id}}, [&tolta](const RispostaServer& r) { tolta = r.ok(); });
        QTRY_VERIFY_WITH_TIMEOUT(tolta, 5000);
    }

    void responsabile_vede_tutto()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        QCOMPARE(m_finestra->ruolo(), QStringLiteral("responsabile"));
        for (const auto* t : {"Magazzino", "Vendite", "Fatture", "Clienti", "Fornitori", "Chiusure",
                              "Resi da verificare", "Negozio"})
            QVERIFY2(abilitata(t), t);
        QVERIFY(!abilitata(QStringLiteral("Operatori")));   // solo amministratore

        vai(QStringLiteral("Magazzino"));
        auto* sottoscorta = m_finestra->findChild<TabellaServer*>("sottoscorta");
        auto* passive = m_finestra->findChild<TabellaServer*>("passive");
        QVERIFY(sottoscorta && passive);
        // Su un database appena creato: 3 articoli sottoscorta e 2 fatture passive. In un secondo
        // giro sullo stesso database il carico dalla fattura di prova (più sotto) ne ha già tolto
        // uno per parte.
        QTRY_VERIFY_WITH_TIMEOUT(sottoscorta->righe().size() >= 2 && sottoscorta->righe().size() <= 3, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(passive->righe().size() >= 1 && passive->righe().size() <= 2, 5000);
        foto(QStringLiteral("magazzino"));

        vai(QStringLiteral("Vendite"));
        QTRY_VERIFY_WITH_TIMEOUT(!m_finestra->findChild<TabellaServer*>("incassi")->righe().isEmpty(), 5000);
        foto(QStringLiteral("vendite"));

        vai(QStringLiteral("Chiusure"));
        auto* chiusure = m_finestra->findChild<TabellaServer*>("chiusure");
        // Altri test (test_cassa_server) aggiungono chiusure: si cerca quella dei dati di prova.
        QTRY_VERIFY_WITH_TIMEOUT(!chiusure->righe().isEmpty(), 5000);
        int prova = -1;
        for (int i = 0; i < chiusure->righe().size(); ++i)
            if (chiusure->righe()[i].toObject().value("rt_azzeramento").toInt() == 1)
                prova = i;
        QVERIFY(prova >= 0);
        QCOMPARE(chiusure->righe()[prova].toObject().value("quadra").toBool(), false);
        chiusure->tabella()->selectRow(prova);
        QTest::qWait(800);
        foto(QStringLiteral("chiusure"));

        vai(QStringLiteral("Resi da verificare"));
        foto(QStringLiteral("resi"));
    }

    // Carico dalla fattura passiva FT/2026/0457 (righe dall'XML, vedi dati_sviluppo.sql).
    // Va lanciato su un database appena creato (avvia.ps1 -Nuovo -MigrazioniExtra ...).
    void carico_da_fattura_passiva()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        vai(QStringLiteral("Magazzino"));
        auto* passive = m_finestra->findChild<TabellaServer*>("passive");
        QTRY_VERIFY_WITH_TIMEOUT(!passive->righe().isEmpty(), 5000);
        int riga = -1;
        for (int i = 0; i < passive->righe().size(); ++i)
            if (passive->righe()[i].toObject().value("numero").toString() == "FT/2026/0457")
                riga = i;
        if (riga < 0)
            QSKIP("Fattura di prova già caricata o migrazione del backend assente: ricreare il server con -Nuovo");
        passive->tabella()->selectRow(riga);

        // Giacenza del detersivo prima del carico (altri test possono averne venduto).
        qint64 prima = -1;
        {
            bool fatto = false;
            m_finestra->findChild<ClientServer*>()->leggi(
                "giacenze?select=quantita&articolo_id=eq.00000000-0000-0000-00de-000000000a01",
                [&](const RispostaServer& r) {
                    prima = r.json().array().first().toObject().value("quantita").toInteger();
                    fatto = true;
                });
            QTRY_VERIFY_WITH_TIMEOUT(fatto, 5000);
        }

        bool fatto = false;
        QTimer::singleShot(0, this, [&fatto] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* t = d->findChild<QTableWidget*>("righe_carico");
            QTRY_COMPARE_WITH_TIMEOUT(t->rowCount(), 3, 5000);
            // Riga 1: detersivo abbinato dal barcode, già spuntato.
            QCOMPARE(t->item(0, 0)->checkState(), Qt::Checked);
            QVERIFY(t->item(0, 3)->text().startsWith("1001"));
            QCOMPARE(t->item(0, 4)->text(), QStringLiteral("24"));
            // Riga 2: carta igienica in cartoni, codice del fornitore sconosciuto: si sceglie l'articolo.
            QCOMPARE(t->item(1, 0)->checkState(), Qt::Unchecked);
            t->item(1, 3)->setText("1002");
            QTRY_COMPARE_WITH_TIMEOUT(t->item(1, 0)->checkState(), Qt::Checked, 5000);
            t->item(1, 4)->setText("24");      // 2 cartoni da 12
            t->item(1, 5)->setText("1,30");    // 15,60 / 12
            // Riga 3: trasporto, non è merce.
            QCOMPARE(t->item(2, 0)->checkState(), Qt::Unchecked);
            auto* ok = d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            QVERIFY(ok->isEnabled());
            // "Approva e carica" chiede conferma: si risponde Sì
            QTimer::singleShot(0, d, [] {
                if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                    m->button(QMessageBox::Yes)->click();
            });
            ok->click();
            QTRY_VERIFY_WITH_TIMEOUT(!d->isVisible(), 5000);
            fatto = true;
        });
        m_finestra->findChild<QPushButton*>("carico_da_fattura")->click();
        QVERIFY(fatto);

        // Si apre il riepilogo dei costi con i due articoli caricati
        auto* variazioni = m_finestra->findChild<DialogoVariazioni*>();
        QVERIFY(variazioni && variazioni->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(variazioni->findChild<QTableWidget*>("righe_variazioni")->rowCount(), 2, 5000);
        variazioni->accept();

        // La fattura è collegata e sparisce dall'elenco; il carico compare; giacenza aumentata.
        auto* carichi = m_finestra->findChild<TabellaServer*>("carichi");
        QTRY_COMPARE_WITH_TIMEOUT(carichi->righe().size(), 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(std::none_of(passive->righe().begin(), passive->righe().end(), [](const QJsonValue& v) {
            return v.toObject().value("numero").toString() == "FT/2026/0457"; }), 5000);
        vai(QStringLiteral("Articoli"));
        auto* articoli = m_finestra->findChild<TabellaServer*>("articoli_server");
        QTRY_COMPARE_WITH_TIMEOUT(articoli->righe().size(), 7, 5000);
        for (const auto& v : articoli->righe()) {
            const auto a = v.toObject();
            if (a.value("codice").toString() == "1001")
                QCOMPARE(valoreCampo(a, "giacenze.quantita").toInteger(), prima + 24000);
        }
        foto(QStringLiteral("articoli"));
    }

    void fattura_da_scontrino()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        vai(QStringLiteral("Clienti"));
        auto* clienti = m_finestra->findChild<TabellaServer*>("clienti");
        // 3 nei dati di prova; test_importazione ne aggiunge altri sullo stesso server.
        QTRY_VERIFY_WITH_TIMEOUT(clienti->righe().size() >= 3, 5000);
        foto(QStringLiteral("clienti"));

        vai(QStringLiteral("Fatture"));
        auto* fatture = m_finestra->findChild<TabellaServer*>("fatture");
        QTest::qWait(500);
        const int prima = fatture->righe().size();

        QString fatturata;
        bool fatto = false;
        QTimer::singleShot(0, this, [&fatto, &fatturata] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* cliente = d->findChildren<QComboBox*>().first();
            QTRY_VERIFY_WITH_TIMEOUT(cliente->isEnabled() && cliente->count() > 1, 5000);
            cliente->setCurrentIndex(cliente->findText("Bar Centrale Snc"));
            auto* vendite = d->findChild<TabellaServer*>();
            QTRY_VERIFY_WITH_TIMEOUT(!vendite->righe().isEmpty(), 5000);
            fatturata = vendite->righe().first().toObject().value("id").toString();
            vendite->tabella()->selectRow(0);
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            QTRY_VERIFY_WITH_TIMEOUT(!d->isVisible(), 5000);
            fatto = true;
        });
        m_finestra->findChild<QPushButton*>("nuova_fattura")->click();
        QVERIFY(fatto);
        // Uno scontrino già fatturato (anche dalla cassa) non si propone più
        bool sparito = false;
        QTimer::singleShot(0, this, [&sparito, &fatturata] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QTest::qWait(1500);
            const auto righe = d->findChild<TabellaServer*>()->righe();
            sparito = !fatturata.isEmpty() && std::none_of(righe.begin(), righe.end(), [&](const QJsonValue& v) {
                return v.toObject().value("id").toString() == fatturata;
            });
            d->reject();
        });
        m_finestra->findChild<QPushButton*>("nuova_fattura")->click();
        QVERIFY(sparito);
        QTRY_COMPARE_WITH_TIMEOUT(fatture->righe().size(), prima + 1, 5000);
        const auto f = fatture->righe().first().toObject();
        QCOMPARE(f.value("cliente").toString(), QStringLiteral("Bar Centrale Snc"));
        QCOMPARE(f.value("stato").toString(), QStringLiteral("da_inviare"));

        // Bollo trimestrale: la vista risponde (nessuna fattura esente oltre 77,47 nei dati di prova).
        bool bollo = false;
        QTimer::singleShot(0, this, [&bollo] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* t = d->findChild<TabellaServer*>("bolli");
            QVERIFY(t);
            QTest::qWait(1000);
            QVERIFY(!t->findChildren<QLabel*>().last()->text().startsWith("Errore"));
            d->reject();
            bollo = true;
        });
        m_finestra->findChild<QPushButton*>("bollo")->click();
        QVERIFY(bollo);
        fatture->tabella()->selectRow(0);
        foto(QStringLiteral("fatture"));
    }

    void riepilogo_commercialista_dal_server()
    {
        // Tutte le viste del riepilogo rispondono al responsabile (niente errori di permessi o di colonne)
        apri(QStringLiteral("responsabile@negozio.lan"));
        vai(QStringLiteral("Vendite"));
        bool fatto = false;
        QTimer::singleShot(0, this, [&fatto] {
            auto* d = qobject_cast<DialogoCommercialista*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QTRY_VERIFY_WITH_TIMEOUT(d->pronto() || d->findChild<QLabel*>("commercialista_stato")->text().startsWith("Non letto"), 10000);
            QVERIFY2(d->pronto(), qPrintable(d->findChild<QLabel*>("commercialista_stato")->text()));
            QVERIFY(d->findChild<QTableWidget*>("commercialista_anteprima")->rowCount() >= 14);   // mese vuoto, senza bollo
            QVERIFY(d->findChild<QPushButton*>("commercialista_salva")->isEnabled());
            // Il mese in corso: le vendite di prova sono di questi giorni
            d->findChild<QDateEdit*>("commercialista_mese")->setDate(QDate::currentDate());
            QVERIFY(!d->pronto());
            QTRY_VERIFY_WITH_TIMEOUT(d->pronto(), 10000);
            QCOMPARE(d->dati().mese.day(), 1);
            QVERIFY(!d->dati().venduto.isEmpty());
            QVERIFY(!fogliCommercialista(d->dati())[1].righe.isEmpty());
            d->reject();
            fatto = true;
        });
        m_finestra->findChild<QPushButton*>("pulsante_commercialista")->click();
        QVERIFY(fatto);
    }

    void prima_installazione_della_cassa()
    {
        // Come la farà chi installa: "Cerca il server" (lo trova su questo PC), poi nome e
        // PIN di un amministratore. La gestione li chiede nella sua schermata di accesso
        const QUrl sviluppo(qEnvironmentVariable("MDR_SERVER_SVILUPPO"));
        PrimaInstallazione guida(Postazione::Cassa, Impostazioni{});
        guida.show();
        auto* server = guida.findChild<QLineEdit*>("guida_server");
        auto* chiave = guida.findChild<QLineEdit*>("guida_chiave");
        server->setText(QStringLiteral("127.0.0.1:%1").arg(sviluppo.port()));   // la porta del server di sviluppo
        guida.next();
        guida.findChild<QPushButton*>("guida_cerca_server")->click();
        QTRY_VERIFY_WITH_TIMEOUT(guida.collegato(), 15000);
        QCOMPARE(chiave->text(), qEnvironmentVariable("MDR_CHIAVE_SVILUPPO"));   // la chiave l'ha data il server

        // Solo l'indirizzo, senza chiave: la chiede al server
        chiave->clear();
        guida.provaServer();
        QTRY_VERIFY_WITH_TIMEOUT(guida.collegato(), 8000);
        QCOMPARE(chiave->text(), qEnvironmentVariable("MDR_CHIAVE_SVILUPPO"));

        guida.next();
        QVERIFY(!guida.button(QWizard::NextButton)->isEnabled());
        auto* nome = guida.findChild<QLineEdit*>("guida_nome");
        auto* esito = guida.findChild<QLabel*>("guida_stato_accesso");
        nome->setText("Nessuno");
        guida.next();
        QTRY_COMPARE_WITH_TIMEOUT(esito->text(), QStringLiteral("Nessun utente si chiama così"), 8000);
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Accesso));
        // Il responsabile non collega le casse
        nome->setText("responsabile");
        guida.next();
        QTRY_VERIFY_WITH_TIMEOUT(esito->text().contains("serve un amministratore"), 8000);
        nome->setText("Andrea (amministratore)");
        guida.next();
        QTRY_COMPARE_WITH_TIMEOUT(guida.currentId(), int(PrimaInstallazione::Cassa), 8000);
        QVERIFY(guida.amministratoreEntrato());

        // CASSA1 ha già il suo PC: si propone la prossima; scegliendola lo stesso si chiede la spunta
        auto* terminale = guida.findChild<QLineEdit*>("guida_terminale");
        auto* sostituisci = guida.findChild<QCheckBox*>("guida_sostituisci");
        QVERIFY(terminale->text() != QLatin1String("CASSA1") && terminale->text().startsWith("CASSA"));
        auto* connessione = guida.findChild<QComboBox*>("guida_rt_connessione");
        connessione->setCurrentIndex(connessione->findData(int(ConnessioneRt::Simulatore)));
        terminale->setText("cassa1");
        QVERIFY(!sostituisci->isVisible());
        guida.next();
        QTRY_VERIFY_WITH_TIMEOUT(sostituisci->isVisible(), 8000);
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Cassa));
        QVERIFY(guida.impostazioni().refreshToken.isEmpty());   // CASSA1 resta al suo PC: serve agli altri test
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            QTest::qWait(100);
            guida.grab().save(cartella + "/guida_cassa_gia_collegata.png");
        }

        // Una cassa solo per la prova: collegata, sostituita, eliminata
        const QString prova = QStringLiteral("PROVA-GUIDA");
        terminale->setText(prova);
        guida.next();
        QTRY_COMPARE_WITH_TIMEOUT(guida.currentId(), int(PrimaInstallazione::Fine), 8000);
        const auto imp = guida.impostazioni();
        QCOMPARE(imp.terminale, prova);
        QVERIFY(guida.cassaCollegata() && !imp.refreshToken.isEmpty());

        DialogoCollegaCassa d(QUrl(imp.server), imp.apiKey, prova);
        d.show();
        d.findChild<QLineEdit*>("collega_nome")->setText("admin");   // il vecchio nome utente vale ancora
        d.findChild<QPushButton*>("collega_ok")->click();
        auto* spunta = d.findChild<QCheckBox*>("collega_sostituisci");
        QTRY_VERIFY_WITH_TIMEOUT(spunta->isVisible(), 8000);
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
            QTest::qWait(100);
            d.grab().save(cartella + "/collega_cassa.png");
        }
        spunta->setChecked(true);
        d.findChild<QPushButton*>("collega_ok")->click();
        QTRY_COMPARE_WITH_TIMEOUT(d.result(), int(QDialog::Accepted), 8000);
        QCOMPARE(d.codice(), prova);
        QVERIFY(!d.refreshToken().isEmpty() && d.refreshToken() != imp.refreshToken);

        ClientServer admin;
        admin.configura(QUrl(imp.server), imp.apiKey);
        QSignalSpy entrato(&admin, &ClientServer::accessoRiuscito);
        admin.accediConNome("ANDREA (amministratore)");
        QVERIFY(entrato.wait(8000));
        QCOMPARE(entrato.first().first().toString(), QStringLiteral("Andrea (amministratore)"));
        std::optional<RispostaServer> eliminata;
        admin.rpc("elimina_cassa", {{"p_codice", prova}}, [&](const RispostaServer& r) { eliminata = r; });
        QTRY_VERIFY_WITH_TIMEOUT(eliminata, 8000);
        QVERIFY2(eliminata->ok(), qPrintable(eliminata->errore));
    }

    void prima_installazione_col_server()
    {
        // Tutta la procedura contro il server di sviluppo: chiave sbagliata, poi giusta; accesso col nome
        PrimaInstallazione guida(Postazione::Gestione, Impostazioni{});
        guida.show();
        guida.next();
        auto* server = guida.findChild<QLineEdit*>("guida_server");
        auto* chiave = guida.findChild<QLineEdit*>("guida_chiave");
        auto* stato = guida.findChild<QLabel*>("guida_stato_server");
        server->setText(qEnvironmentVariable("MDR_SERVER_SVILUPPO"));
        chiave->setText("chiave-sbagliata");
        guida.provaServer();
        QTRY_VERIFY_WITH_TIMEOUT(stato->text().contains("chiave è sbagliata"), 8000);
        chiave->setText(qEnvironmentVariable("MDR_CHIAVE_SVILUPPO"));
        guida.provaServer();
        QTRY_VERIFY_WITH_TIMEOUT(guida.collegato(), 8000);
        QVERIFY(guida.button(QWizard::NextButton)->isEnabled());
        guida.next();
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Fine));   // niente account: il nome dopo
        const auto imp = guida.impostazioni();
        QVERIFY(imp.server.startsWith("http"));

        // La gestione aperta con queste impostazioni chiede il nome
        m_archivio = std::make_unique<ArchivioLocale>(QStringLiteral(":memory:"));
        QVERIFY(m_archivio->apri());
        m_finestra = std::make_unique<FinestraGestione>(*m_archivio, imp, m_dir.filePath("guida.ini"), QStringLiteral("prova"));
        m_finestra->show();
        QVERIFY(!schede()->isVisible());
        auto* nome = m_finestra->findChild<QLineEdit*>("accesso_nome");
        nome->setText("nessuno");
        auto* entra = m_finestra->findChild<QPushButton*>("accesso_avanti");
        entra->click();
        QTRY_COMPARE_WITH_TIMEOUT(m_finestra->findChild<QLabel*>("accesso_esito")->text(), QStringLiteral("Nessun utente si chiama così"), 10000);
        nome->setText("responsabile");
        entra->click();
        QTRY_VERIFY_WITH_TIMEOUT(m_finestra->ruolo() == QLatin1String("responsabile"), 10000);
        QVERIFY(schede()->isVisible());
    }

    void amministratore_operatori()
    {
        apri(QStringLiteral("admin@negozio.lan"));
        QVERIFY(abilitata(QStringLiteral("Operatori")));
        vai(QStringLiteral("Operatori"));
        auto* operatori = m_finestra->findChild<TabellaServer*>("operatori");
        QTRY_COMPARE_WITH_TIMEOUT(operatori->righe().size(), 4, 5000);
        foto(QStringLiteral("operatori"));
        vai(QStringLiteral("Negozio"));
        foto(QStringLiteral("negozio"));
    }

    // MDR_SCREENSHOT=cartella: un'immagine di ogni scheda a 1024x768, come amministratore e senza
    // modificare dati, quindi anche sul database con i dati importati da SystemApp.
    // MDR_SCREENSHOT: le finestre di dialogo principali, aperte col loro tasto come farebbe l'utente
    // (sono quasi tutte interne al loro file): si fotografano e si chiudono senza salvare.
    void schermate_finestre()
    {
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        if (cartella.isEmpty())
            QSKIP("MDR_SCREENSHOT non impostata");
        apri(QStringLiteral("admin@negozio.lan"));
        const QList<QPair<QString, QString>> finestre{
            {QStringLiteral("Magazzino"), QStringLiteral("carico")},
            {QStringLiteral("Magazzino"), QStringLiteral("inventario")},
            {QStringLiteral("Magazzino"), QStringLiteral("proposta_ordine")},
            {QStringLiteral("Articoli"), QStringLiteral("nuovo_articolo")},
            {QStringLiteral("Articoli"), QStringLiteral("controllo_dati")},
            {QStringLiteral("Promozioni"), QStringLiteral("nuova_promozione")},
            {QStringLiteral("Fatture"), QStringLiteral("nuova_fattura")},
            {QStringLiteral("Vendite"), QStringLiteral("pulsante_commercialista")},
        };
        for (const auto& [scheda, tasto] : finestre) {
            for (int i = 0; i < schede()->count(); ++i)
                if (schede()->tabText(i).startsWith(scheda))
                    schede()->setCurrentIndex(i);
            QTest::qWait(800);
            auto* b = schede()->currentWidget()->findChild<QPushButton*>(tasto);
            QVERIFY2(b, qPrintable(tasto));
            // Si guarda ogni 300 ms se la finestra è comparsa; dopo un secondo (dati caricati) la foto
            bool fatta = false;
            int giri = 0;
            QTimer controllo;
            controllo.setInterval(300);
            connect(&controllo, &QTimer::timeout, [&] {
                QDialog* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                for (auto* w : QApplication::topLevelWidgets())   // anche quelle non modali (Controllo dati)
                    if (!d && w->isVisible() && qobject_cast<QDialog*>(w))
                        d = qobject_cast<QDialog*>(w);
                if (!d || ++giri < 4)
                    return;
                d->grab().save(cartella + QStringLiteral("/finestra_%1.png").arg(tasto));
                qInfo().noquote() << QStringLiteral("%1: %2x%3").arg(tasto).arg(d->width()).arg(d->height());
                fatta = true;
                controllo.stop();
                d->reject();
            });
            controllo.start();
            b->click();
            QTRY_VERIFY_WITH_TIMEOUT(fatta, 15000);
        }
    }

    void schermate()
    {
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        if (cartella.isEmpty())
            QSKIP("MDR_SCREENSHOT non impostata");
        apri(QStringLiteral("admin@negozio.lan"));
        for (int i = 0; i < schede()->count(); ++i) {
            if (!schede()->isTabEnabled(i))
                continue;
            schede()->setCurrentIndex(i);
            // Si aspetta che nessuna tabella della scheda stia ancora caricando.
            QElapsedTimer tempo;
            tempo.start();
            auto caricando = [this] {   // tabelle e intestazioni (es. Vendite) che dicono "Caricamento…"
                for (auto* etichetta : schede()->currentWidget()->findChildren<QLabel*>())
                    if (etichetta->isVisible() && etichetta->text().startsWith("Caricamento"))
                        return true;
                return false;
            };
            QTest::qWait(300);
            while (caricando() && tempo.elapsed() < 30000)
                QTest::qWait(100);
            QTest::qWait(200);
            const auto titolo = schede()->tabText(i);
            qInfo().noquote() << QStringLiteral("%1: %2x%3 (minimo della scheda %6), caricata in %4 ms%5")
                                     .arg(titolo).arg(m_finestra->width()).arg(m_finestra->height())
                                     .arg(tempo.elapsed()).arg(caricando() ? " (ANCORA IN CARICAMENTO)" : "")
                                     .arg(schede()->currentWidget()->minimumSizeHint().width());
            auto nome = titolo.toLower();
            nome.replace(QRegularExpression("[^a-z0-9]+"), "_");
            m_finestra->grab().save(cartella + QStringLiteral("/gestione_%1_%2.png").arg(i, 2, 10, QChar('0')).arg(nome));
            // Con i dati veri ogni scheda deve stare accanto al menu
            QVERIFY2(m_finestra->width() <= misuraFinestra().width(),
                     qPrintable(QStringLiteral("%1 allarga la finestra a %2").arg(titolo).arg(m_finestra->width())));
            QVERIFY2(m_finestra->height() <= misuraFinestra().height(),
                     qPrintable(QStringLiteral("%1 allunga la finestra a %2").arg(titolo).arg(m_finestra->height())));
        }
    }

    void magazziniere_solo_magazzino()
    {
        apri(QStringLiteral("magazzino@negozio.lan"));
        QCOMPARE(m_finestra->ruolo(), QStringLiteral("magazziniere"));
        QVERIFY(abilitata(QStringLiteral("Magazzino")));
        QVERIFY(!abilitata(QStringLiteral("Vendite")));
        QVERIFY(!abilitata(QStringLiteral("Chiusure")));
    }

    // Riepilogo delle variazioni: carico a mano, dal palmare e riaperto dall'elenco; il magazziniere vede e basta
    void riepilogo_dopo_ogni_carico()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        auto* client = m_finestra->findChild<ClientServer*>();
        auto rpc = [client](const QString& nome, const QJsonObject& p) {
            auto esito = std::make_shared<std::optional<RispostaServer>>();
            client->rpc(nome, p, [esito](const RispostaServer& r) { *esito = r; });
            [&] { QTRY_VERIFY_WITH_TIMEOUT(esito->has_value(), 8000); }();
            return esito->value_or(RispostaServer{});
        };
        auto leggi = [client](const QString& cosa) {
            auto esito = std::make_shared<std::optional<RispostaServer>>();
            client->leggi(cosa, [esito](const RispostaServer& r) { *esito = r; });
            [&] { QTRY_VERIFY_WITH_TIMEOUT(esito->has_value(), 8000); }();
            return esito->value_or(RispostaServer{}).json().array();
        };
        // Codici diversi a ogni giro: il server di prova può essere lo stesso
        const QString giro = QString::number(QDateTime::currentSecsSinceEpoch());
        struct Merce { const char* nome; int prezzo, costo; const char* nuovo; const char* situazione; const char* proposto; };
        const Merce merce[] = {
            {"SAPONE LIQUIDO 500ML", 300, 150, "4,00", "In perdita", "8,00"},
            {"CAPSULE CAFFE 10PZ", 300, 150, "18,00", "Costo da controllare", "3,00"},
            {"ACETO BIANCO 1L", 300, 150, "1,80", "Costo salito", "3,60"},
            {"SPUGNE ABRASIVE", 300, 150, "1,00", "Costo sceso", "2,00"},
            {"CANDELE BIANCHE", 300, 0, "1,20", "Primo costo", "3,00"},
            {"SALE FINO 1KG", 300, 150, "1,50", "Uguale", "3,00"},
        };
        const int quanti = int(std::size(merce));
        QStringList ids, barcode;
        for (int i = 0; i < quanti; ++i) {
            barcode << QStringLiteral("V%1%2").arg(giro).arg(i);
            const auto r = rpc(QStringLiteral("crea_articolo"), {{"p", QJsonObject{{"barcode", barcode.last()},
                {"descrizione", merce[i].nome}, {"prezzo_vendita", merce[i].prezzo}, {"costo_ultimo", merce[i].costo}, {"numero_reparto", 1}}}});
            QVERIFY2(r.ok(), qPrintable(r.errore));
            ids << QString::fromUtf8(r.corpo).trimmed().remove(QLatin1Char('"'));
        }
        auto finestra = [this]() -> DialogoVariazioni* {
            for (auto* d : m_finestra->findChildren<DialogoVariazioni*>())
                if (d->isVisible())
                    return d;
            return nullptr;
        };

        // 1. Carico a mano, dalla finestra
        vai(QStringLiteral("Magazzino"));
        bool fatto = false;
        QTimer::singleShot(0, this, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            auto* fornitore = d->findChild<QComboBox*>();
            QTRY_VERIFY_WITH_TIMEOUT(fornitore->isEnabled() && fornitore->count() > 0 && fornitore->currentData().isValid(), 5000);
            QLineEdit* codice = nullptr;
            for (auto* e : d->findChildren<QLineEdit*>())
                if (e->placeholderText().startsWith(QStringLiteral("Codice o barcode")))
                    codice = e;
            QVERIFY(codice);
            auto* t = d->findChild<QTableWidget*>();
            for (int i = 0; i < quanti; ++i) {
                codice->setText(barcode.at(i));
                QTest::keyClick(codice, Qt::Key_Return);
                QTRY_COMPARE_WITH_TIMEOUT(t->rowCount(), i + 1, 5000);
                t->item(i, 2)->setText(QStringLiteral("6"));
                t->item(i, 3)->setText(QString::fromLatin1(merce[i].nuovo));
            }
            auto* ok = d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            QVERIFY(ok->isEnabled());
            ok->click();
            QTRY_VERIFY_WITH_TIMEOUT(!d->isVisible(), 5000);
            fatto = true;
        });
        m_finestra->findChild<QPushButton*>("carico")->click();
        QVERIFY(fatto);

        QTRY_VERIFY_WITH_TIMEOUT(finestra() != nullptr, 5000);
        auto* d = finestra();
        auto* t = d->findChild<QTableWidget*>("righe_variazioni");
        QTRY_COMPARE_WITH_TIMEOUT(t->rowCount(), quanti, 5000);
        for (int i = 0; i < quanti; ++i) {   // nell'ordine: prima chi perde soldi
            QVERIFY2(t->item(i, 1)->text().endsWith(QLatin1String(merce[i].nome)), qPrintable(t->item(i, 1)->text()));
            QCOMPARE(t->item(i, 2)->text(), QString::fromLatin1(merce[i].situazione));
            QCOMPARE(t->item(i, 8)->text(), QString::fromLatin1(merce[i].proposto));
            // Spuntati solo gli aumenti sicuri: non quello col costo da controllare, né i ribassi
            QCOMPARE(t->item(i, 0)->checkState(), i == 0 || i == 2 ? Qt::Checked : Qt::Unchecked);
        }
        QCOMPARE(t->item(2, 5)->text(), QStringLiteral("+0,30 (+20,0%)"));
        QVERIFY(d->findChild<QLabel*>("riepilogo_variazioni")->text().contains(QStringLiteral("2 in perdita")));
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
            d->grab().save(cartella + "/gestione_riepilogo_carico.png");
        d->findChild<QCheckBox*>()->setChecked(true);
        QVERIFY(t->isRowHidden(5) && !t->isRowHidden(4));

        // Prezzo corretto a mano per l'aceto, poi si applicano i due spuntati
        t->item(2, 8)->setText(QStringLiteral("3,69"));
        QPointer<DialogoVariazioni> chiuso(d);
        QTimer::singleShot(0, d, [] {
            if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                m->button(QMessageBox::Yes)->click();
        });
        d->findChild<QPushButton*>("applica_variazioni")->click();
        QTRY_VERIFY_WITH_TIMEOUT(chiuso.isNull(), 5000);
        auto prezzo = [&](int i) {
            return leggi(QStringLiteral("articoli?select=prezzo_vendita&id=eq.") + ids.at(i)).first().toObject().value("prezzo_vendita").toInt();
        };
        QCOMPARE(prezzo(0), 800);
        QCOMPARE(prezzo(1), 300);
        QCOMPARE(prezzo(2), 369);
        QCOMPARE(prezzo(3), 300);

        // 2. Riaperto dall'elenco: costo di prima e prezzo di adesso
        auto* carichi = m_finestra->findChild<TabellaServer*>("carichi");
        QTRY_VERIFY_WITH_TIMEOUT(!carichi->righe().isEmpty(), 5000);
        const auto documento = leggi(QStringLiteral("documenti?select=id&tipo=eq.carico_fornitore&order=created_at.desc&limit=1"))
                                   .first().toObject();
        emit carichi->attivata(documento);
        QTRY_VERIFY_WITH_TIMEOUT(finestra() != nullptr, 5000);
        d = finestra();
        t = d->findChild<QTableWidget*>("righe_variazioni");
        QTRY_COMPARE_WITH_TIMEOUT(t->rowCount(), quanti, 5000);
        for (int i = 0; i < quanti; ++i)
            if (t->item(i, 1)->text().endsWith(QLatin1String("SAPONE LIQUIDO 500ML"))) {
                QCOMPARE(t->item(i, 3)->text(), QStringLiteral("1,50"));
                QCOMPARE(t->item(i, 6)->text(), QStringLiteral("8,00"));
                QCOMPARE(t->item(i, 2)->text(), QStringLiteral("Costo salito"));   // non è più in perdita
            }
        d->accept();
        QTRY_VERIFY_WITH_TIMEOUT(finestra() == nullptr, 5000);

        // 3. Proposto dal palmare e approvato: stesso riepilogo
        const auto fornitore = leggi(QStringLiteral("fornitori?select=id&limit=1")).first().toObject().value("id");
        const auto proposto = rpc(QStringLiteral("proponi_carico"), {{"p", QJsonObject{{"origine", "carico_palmare"},
            {"fornitore_id", fornitore}, {"numero_esterno", "PALM-" + giro},
            {"righe", QJsonArray{QJsonObject{{"articolo_id", ids.at(3)}, {"quantita", 3000}, {"costo_unitario", 160}}}}}}});
        QVERIFY2(proposto.ok(), qPrintable(proposto.errore));
        const auto carico = leggi(QStringLiteral("v_carichi_da_approvare?numero_esterno=eq.PALM-") + giro).first().toObject();
        QTimer::singleShot(0, this, [] {
            auto* a = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(a);
            auto* ok = a->findChild<QPushButton*>("approva_carico");
            QTRY_VERIFY_WITH_TIMEOUT(ok->isEnabled(), 5000);
            QTimer::singleShot(0, a, [] {
                if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                    m->button(QMessageBox::Yes)->click();
            });
            ok->click();
        });
        auto* magazzino = m_finestra->findChild<VistaMagazzino*>();
        magazzino->apriApprovazione(carico);
        QTRY_VERIFY_WITH_TIMEOUT(finestra() != nullptr, 5000);
        t = finestra()->findChild<QTableWidget*>("righe_variazioni");
        QTRY_COMPARE_WITH_TIMEOUT(t->rowCount(), 1, 5000);
        QCOMPARE(t->item(0, 3)->text(), QStringLiteral("1,00"));
        QCOMPARE(t->item(0, 4)->text(), QStringLiteral("1,60"));

        // 4. Il magazziniere vede il riepilogo ma non cambia i prezzi
        m_finestra.reset();
        m_archivio.reset();
        apri(QStringLiteral("magazzino@negozio.lan"));
        m_finestra->findChild<VistaMagazzino*>()->apriVariazioni(documento.value("id").toString());
        QTRY_VERIFY_WITH_TIMEOUT(finestra() != nullptr, 5000);
        d = finestra();
        t = d->findChild<QTableWidget*>("righe_variazioni");
        QTRY_COMPARE_WITH_TIMEOUT(t->rowCount(), quanti, 5000);
        QVERIFY(t->isColumnHidden(0) && t->isColumnHidden(8));
        QVERIFY(!d->findChild<QPushButton*>("applica_variazioni")->isVisible());
    }

    // Aruba a mano: si sceglie dalla finestra, si segna una fattura e si carica quella di un fornitore
    void fatture_con_aruba()
    {
        apri(QStringLiteral("admin@negozio.lan"));
        auto* client = m_finestra->findChild<ClientServer*>();
        auto rpc = [client](const QString& nome, const QJsonObject& p) {
            auto esito = std::make_shared<std::optional<RispostaServer>>();
            client->rpc(nome, p, [esito](const RispostaServer& r) { *esito = r; });
            [&] { QTRY_VERIFY_WITH_TIMEOUT(esito->has_value(), 8000); }();
            return esito->value_or(RispostaServer{});
        };
        rpc(QStringLiteral("rimuovi_configurazione_sdi"), {});
        auto* tabella = vai(QStringLiteral("Fatture")).constFirst();
        auto* aruba = m_finestra->findChild<QPushButton*>("aruba");
        auto* collega = m_finestra->findChild<QPushButton*>("collega_openapi");
        QVERIFY(!aruba->isVisible());

        // La finestra è modale, e alla fine c'è il messaggio di conferma
        bool vista = false;
        QTimer chiudi;
        connect(&chiudi, &QTimer::timeout, this, [&] {
            if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                m->accept();
            } else if (auto* d = qobject_cast<DialogoServizioFatture*>(QApplication::activeModalWidget()); d && !vista) {
                vista = true;
                QVERIFY(d->findChild<QRadioButton*>("aruba_a_mano")->isChecked());   // la scelta senza password
                QVERIFY(!d->findChild<QLineEdit*>("password_aruba")->isEnabled());
                if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
                    d->grab().save(cartella + "/gestione_collega_fatture.png");
                d->findChild<QPushButton*>("salva_servizio")->click();
            }
        });
        chiudi.start(400);
        collega->click();
        chiudi.stop();
        QVERIFY(vista);
        QTRY_VERIFY_WITH_TIMEOUT(aruba->isVisible(), 5000);

        const auto clienti = [&] {
            auto r = std::make_shared<std::optional<RispostaServer>>();
            client->leggi(QStringLiteral("clienti?select=id&indirizzo=not.is.null&comune=not.is.null&cap=not.is.null"
                                         "&partita_iva=not.is.null&limit=1"), [r](const RispostaServer& x) { *r = x; });
            [&] { QTRY_VERIFY_WITH_TIMEOUT(r->has_value(), 8000); }();
            return r->value_or(RispostaServer{}).json().array();
        }();
        if (clienti.isEmpty())
            QSKIP("Nessun cliente completo sul server di sviluppo");
        const auto emessa = rpc(QStringLiteral("emetti_fattura"), {{"p", QJsonObject{
            {"cliente_id", clienti.first().toObject().value("id")},
            {"righe", QJsonArray{QJsonObject{{"descrizione", "Prova Aruba"}, {"quantita", 1000}, {"prezzo_unitario", 1220}, {"aliquota_bp", 2200}}}}}}});
        QVERIFY2(emessa.ok(), qPrintable(emessa.errore));
        const QString id = QJsonDocument::fromJson("[" + emessa.corpo + "]").array().first().toString();
        auto* scheda = m_finestra->findChild<VistaFatture*>();
        auto riga = [&](const QString& stato) {
            scheda->trova(id);
            scheda->aggiorna();
            [&] { QTRY_VERIFY_WITH_TIMEOUT(tabella->selezionata() && tabella->selezionata()->value("id").toString() == id
                                               && tabella->selezionata()->value("stato").toString() == stato, 8000); }();
        };
        auto voce = [&](const char* nome) { return aruba->menu()->findChild<QAction*>(QLatin1String(nome)); };
        riga(QStringLiteral("da_inviare"));
        if (QTest::currentTestFailed())
            return;
        QVERIFY(voce("aruba_salva")->isEnabled() && voce("aruba_caricata")->isEnabled());
        QVERIFY(!voce("aruba_consegnata")->isEnabled());
        foto(QStringLiteral("aruba_a_mano"));
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
            aruba->menu()->grab().save(cartella + "/gestione_menu_aruba.png");
        voce("aruba_caricata")->trigger();
        QTest::qWait(800);
        riga(QStringLiteral("inviata"));
        QVERIFY(voce("aruba_consegnata")->isEnabled() && !voce("aruba_salva")->isEnabled());
        voce("aruba_consegnata")->trigger();
        QTest::qWait(800);
        riga(QStringLiteral("consegnata"));

        // Fattura di un fornitore dal file, due volte, insieme a un file che non c'entra
        const auto stato = rpc(QStringLiteral("stato_sdi"), {}).json().object();
        const QString piva = stato.value("partita_iva").toString().remove(QLatin1String("IT")).trimmed();
        const QString numero = QStringLiteral("AR-%1").arg(QDateTime::currentSecsSinceEpoch());
        auto scrivi = [&](const QString& nome, const QString& testo) {
            QFile f(m_dir.filePath(nome));
            [&] { QVERIFY(f.open(QIODevice::WriteOnly)); }();
            f.write(testo.toUtf8());
            return f.fileName();
        };
        const auto soggetto = [](const QString& tag, const QString& p) {
            return QStringLiteral("<%1><DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>%2</IdCodice></IdFiscaleIVA>"
                                  "<Anagrafica><Denominazione>Prova Aruba</Denominazione></Anagrafica></DatiAnagrafici></%1>").arg(tag, p);
        };
        const QString xml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?><p:FatturaElettronica xmlns:p=\"urn:x\"><FatturaElettronicaHeader>")
            + soggetto(QStringLiteral("CedentePrestatore"), QStringLiteral("22222222222")) + soggetto(QStringLiteral("CessionarioCommittente"), piva)
            + QStringLiteral("</FatturaElettronicaHeader><FatturaElettronicaBody><DatiGenerali><DatiGeneraliDocumento><TipoDocumento>TD01</TipoDocumento>"
                             "<Data>2026-12-05</Data><Numero>%1</Numero></DatiGeneraliDocumento></DatiGenerali><DatiBeniServizi><DettaglioLinee>"
                             "<NumeroLinea>1</NumeroLinea><Descrizione>Merce</Descrizione><Quantita>1.00</Quantita><PrezzoUnitario>1.00</PrezzoUnitario>"
                             "<PrezzoTotale>1.00</PrezzoTotale><AliquotaIVA>22.00</AliquotaIVA></DettaglioLinee><DatiRiepilogo><AliquotaIVA>22.00</AliquotaIVA>"
                             "<ImponibileImporto>1.00</ImponibileImporto><Imposta>0.22</Imposta></DatiRiepilogo></DatiBeniServizi>"
                             "</FatturaElettronicaBody></p:FatturaElettronica>").arg(numero);
        const QString a = scrivi(QStringLiteral("a.xml"), xml);
        std::optional<FattureTrovate> trovate;
        auto controlla = [&](const QStringList& file) {
            trovate.reset();
            controllaFattureFornitori(*client, file, m_finestra.get(), [&](const FattureTrovate& t) { trovate = t; });
            [&] { QTRY_VERIFY_WITH_TIMEOUT(trovate, 8000); }();
        };
        controlla({a, scrivi(QStringLiteral("c.xml"), QStringLiteral("<ciao/>"))});
        QVERIFY2(trovate && trovate->problemi.isEmpty(), "controllo dei file");
        QCOMPARE(trovate->nuove.size(), 1);
        QCOMPARE(trovate->nuove.first().toObject().value("fornitore").toString(), QStringLiteral("Prova Aruba"));
        QCOMPARE(trovate->nuove.first().toObject().value("totale").toInt(), 122);
        QCOMPARE(trovate->saltate, 1);

        // La finestra si accorge di quello che arriva nella cartella Download, ma non importa niente da sola
        QTemporaryDir scaricati;
        const QString ini = m_dir.filePath(QStringLiteral("scartate.ini"));
        DialogoFornitoriAruba fornitori(*client, scaricati.path(), ini, m_finestra.get());
        fornitori.show();
        auto* elenco = fornitori.findChild<TabellaServer*>("elenco_fornitori");
        QTest::qWait(2500);
        QCOMPARE(elenco->righe().size(), 0);
        QVERIFY(!fornitori.findChild<QPushButton*>("importa_fornitore")->isEnabled());
        QString seconda = xml;
        seconda.replace(numero, numero + QStringLiteral("-B"));
        QVERIFY(QFile::copy(a, scaricati.filePath(QStringLiteral("a.xml"))));
        QVERIFY(QFile::copy(a, scaricati.filePath(QStringLiteral("a (1).xml"))));   // scaricata due volte
        QVERIFY(QFile::copy(scrivi(QStringLiteral("d.xml"), seconda), scaricati.filePath(QStringLiteral("d.xml"))));
        QTRY_COMPARE_WITH_TIMEOUT(elenco->righe().size(), 2, 12000);
        controlla({a});
        QCOMPARE(trovate->nuove.size(), 1);   // ancora non registrata
        if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
            fornitori.grab().save(cartella + "/gestione_fornitori_aruba.png");

        // Scarta la seconda: sparisce, si ricorda anche riaprendo e si può rimettere
        auto scegli = [&](const QString& n) {
            for (int i = 0; i < elenco->righe().size(); ++i)
                if (elenco->righe().at(i).toObject().value("numero").toString() == n)
                    elenco->tabella()->selectRow(i);
        };
        auto* scarta = fornitori.findChild<QPushButton*>("scarta_fornitore");
        scegli(numero + QStringLiteral("-B"));
        scarta->click();
        QCOMPARE(elenco->righe().size(), 1);
        QCOMPARE(QSettings(ini, QSettings::IniFormat).value("fatture/fornitori_scartate").toStringList().size(), 1);
        fornitori.findChild<QCheckBox*>("anche_scartate")->setChecked(true);
        QCOMPARE(elenco->righe().size(), 2);
        scegli(numero + QStringLiteral("-B"));
        QCOMPARE(scarta->text(), QStringLiteral("Rimetti tra le nuove"));
        fornitori.findChild<QCheckBox*>("anche_scartate")->setChecked(false);

        // Anteprima, Importa, e sì al controllo di pezzi e prezzi
        scegli(numero);
        bool anteprima = false;
        QTimer rispondi;
        connect(&rispondi, &QTimer::timeout, this, [&] {
            auto* w = QApplication::activeModalWidget();
            if (auto* m = qobject_cast<QMessageBox*>(w)) {
                if (auto* si = m->button(QMessageBox::Yes))
                    si->click();
                else
                    m->accept();
            } else if (auto* fai = w ? w->findChild<QPushButton*>("azione_fattura") : nullptr) {
                anteprima = w->findChild<QTextBrowser*>()->toPlainText().contains(numero);
                if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
                    w->grab().save(cartella + "/gestione_anteprima_fornitore.png");
                fai->click();
            }
        });
        rispondi.start(400);
        fornitori.findChild<QPushButton*>("vedi_fornitore")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!fornitori.daControllare.isEmpty(), 8000);
        rispondi.stop();
        QVERIFY(anteprima);
        controlla({a});
        QCOMPARE(trovate->presenti, 1);

        // Si apre il controllo in Magazzino; chiudendolo il carico non è fatto
        bool aperto = false;
        QTimer controllo;
        connect(&controllo, &QTimer::timeout, this, [&] {
            if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                aperto = true;
                if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
                    d->grab().save(cartella + "/gestione_controlla_fornitore.png");
                d->reject();
            }
        });
        controllo.start(1500);
        emit scheda->controllaFattura(fornitori.daControllare);
        QTRY_VERIFY_WITH_TIMEOUT(aperto, 8000);
        controllo.stop();
        QCOMPARE(schede()->tabText(schede()->currentIndex()).left(9), QStringLiteral("Magazzino"));
        vai(QStringLiteral("Fatture"));

        // Aruba da solo: la password non si rilegge e lasciandola vuota resta quella di prima
        const auto auto1 = rpc(QStringLiteral("salva_configurazione_sdi"), {{"p", QJsonObject{
            {"fornitore", "aruba"}, {"utente", "negozio"}, {"password", "finta-di-prova"}, {"ambiente", "prova"}}}});
        QVERIFY2(auto1.ok() && !auto1.corpo.contains("finta-di-prova"), auto1.corpo.constData());
        scheda->aggiorna();
        QTRY_VERIFY_WITH_TIMEOUT(m_finestra->findChild<QLabel*>("stato_sdi")->text().contains(QStringLiteral("Aruba collegata")), 5000);
        QVERIFY(!aruba->isVisible());
        QVERIFY(!m_finestra->findChild<QWidget*>("consumi_openapi")->isVisible());
        foto(QStringLiteral("aruba_automatica"));
        rpc(QStringLiteral("rimuovi_configurazione_sdi"), {});
    }

    void anno_passato_da_consultare()
    {
        // Con i dati di prova l'anno passato è vuoto; con quelli importati si vede quanto ci mette.
        apri(QStringLiteral("responsabile@negozio.lan"));
        const int anno = qEnvironmentVariableIntValue("MDR_ANNO") ? qEnvironmentVariableIntValue("MDR_ANNO")
                                                                  : QDate::currentDate().year() - 1;
        QElapsedTimer t;
        t.start();
        m_finestra->impostaAnno(anno);
        auto* vista = m_finestra->findChild<VistaReport*>();
        QVERIFY(vista->isVisible());
        const auto finito = [vista] {
            for (auto* e : vista->findChildren<QLabel*>())
                if (e->text().startsWith(QStringLiteral("Incassato")))
                    return true;
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(finito(), 20000);
        QTest::qWait(300);
        // Scontrini pagati in due modi contati una volta sola
        int contate = -2;
        m_finestra->findChild<ClientServer*>()->conta(
            QStringLiteral("vendite?stato=eq.completata&tipo=eq.vendita&") + filtroGiorni(QStringLiteral("data_ora"), QDate(anno, 1, 1), QDate(anno, 12, 31)),
            [&contate](const RispostaServer& r) { contate = r.conteggio; });
        QTRY_VERIFY(contate >= -1);
        QVERIFY(contate >= 0);
        bool giusto = false;
        for (auto* e : vista->findChildren<QLabel*>())
            giusto = giusto || e->text().contains(QStringLiteral(" %1 vendite,").arg(contate));
        QVERIFY2(giusto, qPrintable(QString::number(contate)));
        qInfo("anno %d: %lld ms", anno, t.elapsed());
        foto(QStringLiteral("anno_vendite"));
        auto* scontrini = m_finestra->findChild<TabellaServer*>("scontrini");
        vista->findChild<QTabWidget*>()->setCurrentWidget(scontrini);
        QTest::qWait(1500);
        for (const auto& v : scontrini->righe())
            QCOMPARE(v.toObject().value("data_ora").toString().left(4).toInt(), anno);
        foto(QStringLiteral("anno_scontrini"));
        vai(QStringLiteral("Fatture"));
        foto(QStringLiteral("anno_fatture"));
        vai(QStringLiteral("Chiusure"));
        foto(QStringLiteral("anno_chiusure"));
        // Tornando all'anno in corso il collegamento Openapi si rivede
        m_finestra->impostaAnno(0);
        vai(QStringLiteral("Fatture"));
        QVERIFY(m_finestra->findChild<QPushButton*>("nuova_fattura")->isVisible());
        QVERIFY(m_finestra->findChild<QPushButton*>("collega_openapi")->isVisible());
        vai(QStringLiteral("Vendite"));
        vista->findChild<QTabWidget*>()->setCurrentWidget(scontrini);
        QTRY_VERIFY_WITH_TIMEOUT(!scontrini->righe().isEmpty(), 5000);
        auto* d = new QTimer(this);
        connect(d, &QTimer::timeout, this, [this, d] {
            auto* s = m_finestra->findChild<QDialog*>("dialogo_scontrino");
            auto* righe = s ? s->findChild<TabellaServer*>("righe_scontrino") : nullptr;
            if (!righe || righe->righe().isEmpty())
                return;
            m_righeScontrino = int(righe->righe().size());
            d->deleteLater();
            s->reject();
        });
        d->start(50);
        m_righeScontrino = 0;
        emit scontrini->attivata(scontrini->righe().first().toObject());
        QVERIFY(m_righeScontrino > 0);
    }

    void ricerca_confronto_ferma()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        auto* casella = m_finestra->findChild<QLineEdit*>("cerca_ovunque");
        auto* lista = m_finestra->findChild<QListWidget*>("cerca_risultati");
        QVERIFY(casella->isVisible());
        const auto cerca = [&](const QString& testo) {
            casella->setFocus();
            casella->setText(testo);
            QTRY_VERIFY_WITH_TIMEOUT(lista->isVisible(), 5000);
        };
        const QString parola = qEnvironmentVariable("MDR_CERCA", QStringLiteral("pasta"));
        cerca(parola);
        foto(QStringLiteral("cerca"));
        QVERIFY(lista->count() > 1);
        const QString articolo = lista->currentItem()->text();
        QTest::keyClick(casella, Qt::Key_Return);
        auto tabelle = schede()->currentWidget()->findChildren<TabellaServer*>();
        QVERIFY(schede()->tabText(schede()->currentIndex()).startsWith("Articoli"));
        TabellaServer* articoli = nullptr;
        for (auto* t : tabelle)
            if (t->isVisible() && !articoli)
                articoli = t;
        QVERIFY(articoli);
        QTRY_VERIFY_WITH_TIMEOUT(articoli->selezionata().has_value(), 5000);
        QVERIFY(articolo.startsWith(articoli->selezionata()->value("descrizione").toString()));
        foto(QStringLiteral("cerca_articolo"));

        vai(QStringLiteral("Vendite"));
        QTest::qWait(600);
        foto(QStringLiteral("vendite_grafico"));
        auto* vista = m_finestra->findChild<VistaReport*>();
        auto* linguette = vista->findChild<QTabWidget*>();
        const auto apriLinguetta = [&](const QString& nome) {
            for (int i = 0; i < linguette->count(); ++i)
                if (linguette->tabText(i) == nome)
                    linguette->setCurrentIndex(i);
        };
        apriLinguetta(QStringLiteral("Confronto anni"));
        auto* titolo = m_finestra->findChild<QLabel*>("confronto_titolo");
        QTRY_VERIFY_WITH_TIMEOUT(titolo->text().startsWith("20"), 5000);
        QTest::qWait(100);
        foto(QStringLiteral("confronto"));
        apriLinguetta(QStringLiteral("Merce ferma"));
        auto* ferma = m_finestra->findChild<QLabel*>("ferma_riepilogo");
        QTRY_VERIFY_WITH_TIMEOUT(ferma->text().contains("ferm"), 5000);
        QTest::qWait(100);
        foto(QStringLiteral("merce_ferma"));
        // Una data: gli scontrini di quel giorno
        cerca(QDate::currentDate().toString("dd/MM/yyyy"));
        QTest::keyClick(casella, Qt::Key_Return);
        QCOMPARE(linguette->tabText(linguette->currentIndex()), QStringLiteral("Scontrini"));
    }

    void giacenze_guadagno_scheda()
    {
        apri(QStringLiteral("responsabile@negozio.lan"));
        vai(QStringLiteral("Vendite"));
        auto* linguette = m_finestra->findChild<VistaReport*>()->findChild<QTabWidget*>();
        for (int i = 0; i < linguette->count(); ++i)
            if (linguette->tabText(i) == QLatin1String("Guadagno"))
                linguette->setCurrentIndex(i);
        const QDate oggi = QDate::currentDate();
        m_finestra->findChild<VistaReport*>()->impostaPeriodo(QDate(oggi.year(), 1, 1), oggi);
        auto* guadagno = m_finestra->findChild<QLabel*>("guadagno_riepilogo");
        QTRY_VERIFY_WITH_TIMEOUT(guadagno->text().contains("uadagno"), 5000);
        QTest::qWait(300);
        auto* vista = m_finestra->findChild<QComboBox*>("guadagno_vista");
        for (int i = 0; i < vista->count(); ++i) {
            vista->setCurrentIndex(i);
            QTest::qWait(50);
            foto(QStringLiteral("guadagno_%1").arg(i));
        }

        // La scheda articolo, linguetta Vendite
        auto* casella = m_finestra->findChild<QLineEdit*>("cerca_ovunque");
        casella->setFocus();
        casella->setText(qEnvironmentVariable("MDR_CERCA", QStringLiteral("pasta")));
        QTRY_VERIFY_WITH_TIMEOUT(m_finestra->findChild<QListWidget*>("cerca_risultati")->isVisible(), 5000);
        QTest::keyClick(casella, Qt::Key_Return);
        auto* scheda = m_finestra->findChild<QTabWidget*>("scheda_linguette");
        QTRY_VERIFY_WITH_TIMEOUT(scheda->isVisible() && scheda->isEnabled(), 5000);
        QTest::qWait(200);
        foto(QStringLiteral("scheda_magazzino"));
        scheda->setCurrentIndex(1);
        auto* andamento = m_finestra->findChild<QLabel*>("andamento_titolo");
        QTRY_VERIFY_WITH_TIMEOUT(andamento->text().contains("12 mesi"), 5000);
        QTest::qWait(100);
        foto(QStringLiteral("scheda_vendite"));

        vai(QStringLiteral("Magazzino"));
        QTest::qWait(500);
        foto(QStringLiteral("magazzino_avviso"));
        // Articolo fuori dall'elenco, col codice: si registra la quantità che c'è già
        bool fatto = false;
        QTimer::singleShot(0, this, [&] {
            auto* d = QApplication::activeModalWidget();
            if (!d)
                return;
            QTest::qWait(1500);
            if (const QString cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty())
                d->grab().save(cartella + QStringLiteral("/giacenze.png"));
            auto* codice = d->findChild<QLineEdit*>("giacenze_codice");
            auto* articolo = d->findChild<QLabel*>("giacenze_articolo");
            auto* contati = d->findChild<QLineEdit*>("giacenze_contati");
            codice->setText(QStringLiteral("2001"));
            QTest::keyClick(codice, Qt::Key_Return);
            QTest::qWait(800);
            const QString quanti = articolo->text().section(QLatin1Char(' '), -1);
            contati->setText(quanti);
            QTest::keyClick(contati, Qt::Key_Return);
            QTest::qWait(800);
            fatto = !quanti.isEmpty() && d->findChild<QLabel*>("giacenze_esito")->text().endsWith(QStringLiteral("da %1 a %1").arg(quanti));
            d->close();
        });
        m_finestra->findChild<VistaMagazzino*>()->apriGiacenze();
        if (!qEnvironmentVariableIsSet("MDR_CERCA"))   // con i dati veri il 2001 può essere sotto zero
            QVERIFY(fatto);
    }

    void cassiera_niente()
    {
        // Entra nel server (serve al palmare) ma non nella gestione, che dice perché
        Impostazioni imp;
        imp.server = qEnvironmentVariable("MDR_SERVER_SVILUPPO");
        imp.apiKey = qEnvironmentVariable("MDR_CHIAVE_SVILUPPO");
        m_archivio = std::make_unique<ArchivioLocale>(QStringLiteral(":memory:"));
        QVERIFY(m_archivio->apri());
        m_finestra = std::make_unique<FinestraGestione>(*m_archivio, imp, m_dir.filePath("cassiera.ini"), QStringLiteral("prova"));
        m_finestra->show();
        m_finestra->findChild<QLineEdit*>("accesso_nome")->setText("Sara (cassiera)");
        m_finestra->findChild<QPushButton*>("accesso_avanti")->click();
        auto* esito = m_finestra->findChild<QLabel*>("accesso_esito");
        QTRY_VERIFY_WITH_TIMEOUT(esito->text().contains("solo in cassa"), 10000);
        QTest::qWait(200);
        QVERIFY(esito->isVisible());
        QVERIFY(m_finestra->ruolo().isEmpty() && !schede()->isVisible());
    }
};

QTEST_MAIN(TestGestioneServer)
#include "test_gestione_server.moc"
