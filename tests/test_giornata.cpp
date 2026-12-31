// Una giornata di cassa intera, dal fondo della mattina alla chiusura Z (e il giorno dopo), con la
// finestra vera, il driver Custom su HTTP verso il registratore finto e il server di sviluppo:
//   python strumenti/rt-finto/rt_finto.py --aliquote "22,10,4,5,0" --chiusure 500
//   strumenti/server-sviluppo/avvia.ps1 -Nuovo -Sfondo
// Si salta se mancano MDR_SERVER_SVILUPPO o MDR_RT_FINTO. Le aliquote 4 e 5 sono quelle dei reparti di
// supabase/seed.sql. MDR_RT_ALIQUOTE=reparto prova senza codici IVA in cassa (vale il reparto, come nel
// negozio). Con MDR_XML_GIORNATA=<cartella> salva ogni XML mandato al registratore.

#include "core/barcode.h"
#include "dialogooperatore.h"
#include "finestracassa.h"
#include "fiscal/customxml.h"
#include "italiano.h"
#include "locale/archiviolocale.h"
#include "locale/clientserver.h"
#include "locale/operazionicassa.h"
#include "locale/payloadvendita.h"
#include "locale/sincronizzatore.h"
#include "vistacassa.h"
#include "vistavendite.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

using namespace mdr;

namespace {

// Il trasporto vero, che tiene ogni richiesta e può perdere la risposta (rete caduta a metà).
struct Filo {
    QList<QByteArray> richieste;
    QByteArray perdi;        // perde la risposta della prossima richiesta che contiene questo testo
    QByteArray staccaDopo;   // il cavo si stacca dopo la prossima richiesta che contiene questo testo
    bool staccato = false;   // cavo staccato: non arriva niente
};

class TrasportoConGuasti : public TrasportoRt {
public:
    TrasportoConGuasti(const QString& indirizzo, Filo& filo) : m_vero(indirizzo), m_filo(filo) {}

    RispostaTrasporto invia(const QByteArray& xml, int attesaMs) override
    {
        if (m_filo.staccato)
            return {false, false, {}, QStringLiteral("cavo staccato")};
        m_filo.richieste << xml;
        if (const auto cartella = qEnvironmentVariable("MDR_XML_GIORNATA"); !cartella.isEmpty()) {
            QXmlStreamReader x(xml);
            x.readNextStartElement();
            x.readNextStartElement();
            QFile f(QStringLiteral("%1/%2-%3.xml").arg(cartella).arg(m_filo.richieste.size(), 4, 10, QChar('0')).arg(x.name()));
            if (f.open(QIODevice::WriteOnly))
                f.write(xml);
        }
        auto r = m_vero.invia(xml, attesaMs);
        if (!m_filo.staccaDopo.isEmpty() && xml.contains(m_filo.staccaDopo) && !xml.contains("checkOnly")) {
            m_filo.staccaDopo.clear();
            m_filo.staccato = true;
        }
        if (!m_filo.perdi.isEmpty() && xml.contains(m_filo.perdi) && !xml.contains("checkOnly")) {
            m_filo.perdi.clear();
            return {false, true, {}, QStringLiteral("rete caduta")};
        }
        return r;
    }

private:
    TrasportoHttpCustom m_vero;
    Filo& m_filo;
};

} // namespace

class TestGiornata : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    Filo m_filo;
    std::unique_ptr<ArchivioLocale> m_archivio;
    std::unique_ptr<StampanteCustomXml> m_rt;
    std::unique_ptr<OperazioniCassa> m_op;
    std::unique_ptr<FinestraCassa> m_finestra;
    QTimer m_guardiano;          // preme Sì/OK sulle finestre di messaggio
    QStringList m_messaggi;
    int m_azzeramento = 0;
    int m_foto = 0;
    QMap<QString, qint64> m_giacenze;

    VistaCassa* cassa() { return m_finestra->cassa(); }
    ClientServer& client() { return *m_finestra->findChild<ClientServer*>(); }
    Sincronizzatore& sync() { return *m_finestra->findChild<Sincronizzatore*>(); }

    void foto(const QString& nome, QWidget* w = nullptr)
    {
        const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT");
        if (cartella.isEmpty())
            return;
        QTest::qWait(60);
        (w ? w : m_finestra.get())->grab().save(QStringLiteral("%1/%2_%3.png").arg(cartella).arg(++m_foto, 2, 10, QChar('0')).arg(nome));
    }

    void clic(const QString& nome)
    {
        auto* b = m_finestra->findChild<QPushButton*>(nome);
        QVERIFY2(b && b->isEnabled(), qPrintable(nome));
        b->click();
    }

    bool sincronizza()
    {
        for (int i = 0; i < 1000 && sync().inCorso(); ++i)
            QTest::qWait(10);
        QSignalSpy terminata(&sync(), &Sincronizzatore::terminata);
        sync().sincronizza();
        return terminata.wait(15000) && terminata.first()[0].toBool();
    }

    QJsonArray leggi(const QString& risorsa)
    {
        QJsonArray righe;
        bool fatto = false;
        client().leggi(risorsa, [&](const RispostaServer& r) {
            if (!r.ok())
                qWarning() << risorsa << r.errore;
            righe = r.json().array();
            fatto = true;
        });
        for (int i = 0; i < 1000 && !fatto; ++i)
            QTest::qWait(10);
        return righe;
    }

    qint64 giacenza(const QString& codice)
    {
        const auto a = m_archivio->cerca(codice);
        const auto r = leggi(QStringLiteral("giacenze?articolo_id=eq.%1").arg(a->id.toString(QUuid::WithoutBraces)));
        return r.isEmpty() ? 0 : r[0].toObject().value("quantita").toInteger();
    }

    // Per numero e non per ora: la cassa segna i millesimi, il registratore i secondi
    VenditaLocale ultima()
    {
        const auto v = m_archivio->vendite(QDate::currentDate());
        return *std::max_element(v.cbegin(), v.cend(), [](const auto& a, const auto& b) {
            return std::pair(a.azzeramento, a.numero) < std::pair(b.azzeramento, b.numero);
        });
    }

    // Paga e controlla: carrello vuoto, un documento in più, totale giusto.
    void incassa(TipoPagamento tipo, qint64 totale, std::optional<qint64> importo = std::nullopt)
    {
        const auto prima = m_archivio->vendite(QDate::currentDate()).size();
        QCOMPARE(cassa()->carrello().totale().cents(), totale);
        const int scontrino = cassa()->scontrinoAttivo();
        cassa()->paga(tipo, importo ? std::optional(Money::fromCents(*importo)) : std::nullopt);
        QVERIFY2(cassa()->carrello(scontrino).vuoto(), qPrintable(m_messaggi.join('\n')));
        QCOMPARE(m_archivio->vendite(QDate::currentDate()).size(), prima + 1);
        QCOMPARE(ultima().totale.cents(), totale);
    }

    // Reso dalla scheda Vendite, toccando + sulla riga; ritorna il rimborso in centesimi (-1 = rifiutato).
    qint64 rendi(const VenditaLocale& v, int riga, int volte, TipoPagamento rimborso)
    {
        auto* vendite = m_finestra->vendite();
        m_finestra->findChild<QTabWidget*>()->setCurrentWidget(vendite);
        vendite->aggiorna();
        vendite->findChild<QLineEdit*>("vendite_cerca")->setText(
            QStringLiteral("%1-%2").arg(v.azzeramento, 4, 10, QChar('0')).arg(v.numero, 4, 10, QChar('0')));
        const auto prima = m_archivio->vendite(QDate::currentDate()).size();
        vendite->esegui = [&](QDialog& d) {
            if (!d.findChild<QTableWidget*>("reso_righe"))
                return int(QMessageBox::Ok);
            for (int i = 0; i < volte; ++i)
                d.findChild<QPushButton*>(QStringLiteral("reso_piu_%1").arg(riga))->click();
            auto* c = d.findChild<QComboBox*>("reso_rimborso");
            c->setCurrentIndex(c->findData(int(rimborso)));
            if (m_foto && !m_fotoReso) {
                m_fotoReso = true;
                d.show();
                foto(QStringLiteral("reso"), &d);
            }
            return int(QDialog::Accepted);
        };
        vendite->reso();
        m_finestra->findChild<QTabWidget*>()->setCurrentWidget(cassa());
        const bool uscito = m_archivio->vendite(QDate::currentDate()).size() == prima + 1;
        return uscito ? ultima().totale.cents() : -1;
    }
    bool m_fotoReso = false;

    void annullaVendita(const VenditaLocale& v)
    {
        auto* vendite = m_finestra->vendite();
        vendite->aggiorna();
        vendite->findChild<QLineEdit*>("vendite_cerca")->setText(
            QStringLiteral("%1-%2").arg(v.azzeramento, 4, 10, QChar('0')).arg(v.numero, 4, 10, QChar('0')));
        vendite->findChild<QPushButton*>("vendite_annulla")->click();
    }

    int contaRichieste(const QByteArray& testo)
    {
        int n = 0;
        for (const auto& r : m_filo.richieste)
            n += r.contains(testo) && !r.contains("checkOnly");
        return n;
    }

    QJsonObject riconciliazione(int azzeramento)
    {
        const auto r = leggi(QStringLiteral("v_riconciliazione_chiusure?rt_matricola=eq.%1&rt_azzeramento=eq.%2")
                                 .arg(m_rt->matricola()).arg(azzeramento));
        return r.isEmpty() ? QJsonObject() : r[0].toObject();
    }

    void verificaAliquote(int azzeramento)
    {
        const auto aliquote = leggi(QStringLiteral("v_riconciliazione_chiusure_aliquote?rt_matricola=eq.%1&rt_azzeramento=eq.%2")
                                        .arg(m_rt->matricola()).arg(azzeramento));
        QVERIFY(!aliquote.isEmpty());
        for (const auto& a : aliquote)
            QVERIFY2(a.toObject().value("differenza").toInteger() == 0, QJsonDocument(aliquote).toJson());
    }

private slots:
    void initTestCase()
    {
        if (qEnvironmentVariable("MDR_SERVER_SVILUPPO").isEmpty() || qEnvironmentVariable("MDR_RT_FINTO").isEmpty())
            QSKIP("Servono MDR_SERVER_SVILUPPO e MDR_RT_FINTO (vedi in cima al file)");
        QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
        usaItaliano(*qApp);
        m_archivio = std::make_unique<ArchivioLocale>(QStringLiteral(":memory:"));
        QVERIFY(m_archivio->apri());
        auto conf = ConfigurazioneCustom::daTesto({}, qEnvironmentVariable("MDR_RT_ALIQUOTE", QStringLiteral("2200=1; 1000=2; 400=3; 500=4; N4=5")));
        conf.barcode = 1;   // codice a barre in fondo a ogni scontrino
        m_rt = std::make_unique<StampanteCustomXml>(
            std::make_unique<TrasportoConGuasti>(qEnvironmentVariable("MDR_RT_FINTO"), m_filo),
            conf);
        m_rt->impostaPausaRiprova(0);
        QString errore;
        QVERIFY2(m_rt->leggiInformazioni(&errore), qPrintable(errore));
        m_azzeramento = m_rt->stato().numeroAzzeramento;
        m_op = std::make_unique<OperazioniCassa>(*m_archivio, *m_rt, QStringLiteral("CASSA1"));
        Impostazioni imp;
        imp.server = qEnvironmentVariable("MDR_SERVER_SVILUPPO");
        imp.apiKey = qEnvironmentVariable("MDR_CHIAVE_SVILUPPO");
        imp.terminale = QStringLiteral("CASSA1");
        m_finestra = std::make_unique<FinestraCassa>(*m_archivio, *m_op, imp, m_dir.filePath("cassa.ini"), QStringLiteral("prova"));
        m_finestra->resize(1024, 768);
        m_finestra->show();
        connect(&m_guardiano, &QTimer::timeout, this, [this] {
            auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!m)
                return;
            m_messaggi << m->text();
            if (m->windowTitle() == QLatin1String("Chiusura Z") && m->button(QMessageBox::Yes))
                foto(QStringLiteral("chiusura_conferma"), m);
            auto* b = m->button(QMessageBox::Yes) ? m->button(QMessageBox::Yes) : m->button(QMessageBox::Ok);
            b->click();
        });
        m_guardiano.start(20);

        QSignalSpy accesso(&client(), &ClientServer::accessoRiuscito);
        client().accedi(QStringLiteral("cassa1@negozio.lan"), QStringLiteral("prova"));
        QVERIFY(accesso.wait(5000));
        QTest::qWait(500);
        QVERIFY(sincronizza());
        QVERIFY(m_archivio->cerca("1001"));
        for (const char* c : {"1001", "1002", "1003", "2001", "2002", "3001", "3002"})
            m_giacenze[c] = giacenza(c);
        QTimer::singleShot(0, this, [] {
            auto* d = qobject_cast<DialogoOperatore*>(QApplication::activeModalWidget());
            QVERIFY(d && d->scegli("Sara (cassiera)"));
        });
        cassa()->cambiaOperatore();
        QVERIFY(!m_op->operatore().isNull());
    }

    void cleanupTestCase()
    {
        m_guardiano.stop();
        m_finestra.reset();
        m_op.reset();
        m_rt.reset();
        m_archivio.reset();
    }

    void a_fondo_cassa()
    {
        QString errore;
        QVERIFY2(m_op->registraMovimento(QStringLiteral("fondo"), Money::fromCents(10000), {}, &errore), qPrintable(errore));
        QCOMPARE(m_op->riepilogo().contantiCassetto().cents(), 10000);
        QCOMPARE(m_op->riepilogo().azzeramento, m_azzeramento);
    }

    void b_contanti_con_resto_ed_esatti()
    {
        cassa()->leggi("2*1001");
        cassa()->leggi("2001");
        foto("scontrino");
        incassa(TipoPagamento::Contanti, 467, 1000);
        QCOMPARE(cassa()->restoMostrato().cents(), 533);
        foto("resto");
        cassa()->leggi("1003");
        incassa(TipoPagamento::Contanti, 99, 99);
    }

    void c_carta_con_tutte_le_aliquote_e_lotteria()
    {
        for (const char* c : {"1002", "2002", "3001"})
            cassa()->leggi(c);
        QVERIFY(cassa()->vendiReparto(4, Money::fromCents(500), QStringLiteral("Integratore è così")));
        QVERIFY(cassa()->vendiReparto(5, Money::fromCents(300)));
        QVERIFY(cassa()->impostaCodiceLotteria("AB12CD34"));
        incassa(TipoPagamento::Carta, 249 + 229 + 135 + 500 + 300);
        QCOMPARE(contaRichieste("setLotteryCode"), 1);
    }

    void d_bancomat_con_codice_fiscale()
    {
        cassa()->leggi("1001");
        QVERIFY(cassa()->impostaCodiceFiscale("RSSMRA80A01H501U"));
        incassa(TipoPagamento::Bancomat, 189);
        QCOMPARE(contaRichieste("RSSMRA80A01H501U"), 1);
    }

    void e_non_riscosso()
    {
        cassa()->leggi("3*1003");
        incassa(TipoPagamento::NonRiscosso, 297);
    }

    void f_pagamenti_misti()
    {
        cassa()->leggi("4*1002");   // 9,96: 5 in contanti, il resto con la carta
        cassa()->paga(TipoPagamento::Contanti, Money::fromCents(500));
        QCOMPARE(cassa()->carrello().residuo().cents(), 496);
        foto("misto");
        incassa(TipoPagamento::Carta, 996);
        cassa()->leggi("2*2001");   // 1,78: 1 con la carta, 2 euro in contanti, resto 1,22
        cassa()->paga(TipoPagamento::Carta, Money::fromCents(100));
        incassa(TipoPagamento::Contanti, 178, 200);
        QCOMPARE(cassa()->restoMostrato().cents(), 122);
    }

    void g_peso_sconti_storno_e_due_scontrini()
    {
        cassa()->leggi("0,350*3002");   // 1,12
        incassa(TipoPagamento::Contanti, 112, 112);
        cassa()->leggi("3*1001");       // 5,67 - 1,00 = 4,67: si renderà un pezzo alla volta
        QVERIFY(cassa()->applicaSconto(VistaCassa::ModoSconto::EuroTotale, Money::fromCents(100)));
        incassa(TipoPagamento::Contanti, 467, 500);
        cassa()->leggi("2002");         // 2,29 - 10% = 2,06
        QVERIFY(cassa()->applicaSconto(VistaCassa::ModoSconto::PercentualeRiga, Money::fromCents(1000)));
        cassa()->leggi("1003");
        cassa()->stornaRiga(1);
        // Il cliente cerca il portafoglio: un altro passa sul secondo scontrino
        cassa()->cambiaScontrino(1);
        cassa()->leggi("3001");
        incassa(TipoPagamento::Contanti, 135, 135);
        incassa(TipoPagamento::Carta, 206);
    }

    void h_promozione_3x2()
    {
        const auto prima = m_archivio->promozioni();
        Promozione p;
        p.id = QUuid::createUuid();
        p.nome = QStringLiteral("3x2 spugne");
        p.tipo = Promozione::Tipo::PrendiPaghi;
        p.dal = QDate::currentDate();
        p.quantita = 3;
        p.paga = 2;
        p.articoli = {m_archivio->cerca("1003")->id};
        p.aggiornata = QDateTime::currentDateTimeUtc();
        QVERIFY(m_archivio->sostituisciPromozioni({p}));
        cassa()->aggiornaPromozioni();
        cassa()->leggi("3*1003");
        incassa(TipoPagamento::Contanti, 198, 198);
        QCOMPARE(contaRichieste("3X2 SPUGNE"), 1);
        QVERIFY(m_archivio->sostituisciPromozioni(prima));
        cassa()->aggiornaPromozioni();
    }

    void i_resi()
    {
        // Giornale di oggi, dalla più recente
        const auto vendite = m_archivio->vendite(QDate::currentDate());
        const auto trova = [&](qint64 totale, int righe = 1) {
            for (const auto& v : vendite)
                if (v.totale.cents() == totale && righeDaPayload(v.payload).size() == righe)
                    return v;
            return VenditaLocale{};
        };
        // Con sconto, un pezzo alla volta: in tutto si rende quello che è stato pagato, non un centesimo di più
        const auto scontata = trova(467);
        qint64 reso = 0;
        for (int i = 0; i < 3; ++i) {
            const auto r = rendi(scontata, 0, 1, TipoPagamento::Contanti);
            QVERIFY2(r > 0, qPrintable(m_messaggi.value(m_messaggi.size() - 1)));
            reso += r;
        }
        QCOMPARE(reso, 467);
        QVERIFY(m_op->quantitaRendibili(scontata.id).first().millesimi() == 0);
        // Reso sulla carta: anche il documento di reso dice carta
        QCOMPARE(rendi(trova(996), 0, 1, TipoPagamento::Carta), 249);
        const auto xml = QString::fromUtf8(m_filo.richieste.last());
        QVERIFY2(xml.contains("paymentType=\"3\""), qPrintable(xml));
        // Merce a peso
        QCOMPARE(rendi(trova(112), 0, 1, TipoPagamento::Contanti), 112);
        // Reso di una riga esente e di quella al 5%
        const auto mista = trova(1413, 5);
        QCOMPARE(rendi(mista, 4, 1, TipoPagamento::Carta), 300);
        QCOMPARE(rendi(mista, 3, 1, TipoPagamento::Carta), 500);
        // Uno scontrino con resi non si annulla
        QVERIFY(!m_op->annulla(mista.id).ok);
    }

    // Cambio merce dal codice a barre dello scontrino, letto alla cassa
    void avviaCambio(const VenditaLocale& v)
    {
        auto* vendite = m_finestra->vendite();
        vendite->esegui = [](QDialog& d) {
            d.findChild<QPushButton*>("reso_piu_0")->click();
            return int(QDialog::Accepted);
        };
        cassa()->leggi(codiceScontrino(v.id));
        clic("vendite_cambio");
        QVERIFY(cassa()->cambio());
    }

    void i2_cambio_merce()
    {
        // 2,49 per uno da 1,89: si rendono 60 centesimi
        cassa()->leggi("1002");
        incassa(TipoPagamento::Contanti, 249, 249);
        const auto prima = ultima();
        QCOMPARE(contaRichieste("code=\"" + codiceScontrino(prima.id).toUtf8() + "\""), 1);
        avviaCambio(prima);
        cassa()->leggi("1001");
        const auto n = m_archivio->vendite(QDate::currentDate()).size();
        cassa()->paga(TipoPagamento::Contanti);
        QVERIFY2(cassa()->carrello().vuoto(), qPrintable(m_messaggi.join('\n')));
        QCOMPARE(m_archivio->vendite(QDate::currentDate()).size(), n + 2);
        QCOMPARE(cassa()->restoMostrato().cents(), 60);

        // 0,99 per uno da 2,49, differenza sulla carta. Dopo il reso il registratore si stacca: il
        // reso non si ripete, si ripete solo lo scontrino nuovo.
        cassa()->leggi("1003");
        incassa(TipoPagamento::Contanti, 99, 99);
        avviaCambio(ultima());
        cassa()->leggi("1002");
        const int resi = contaRichieste("beginRtDocRefund");
        m_filo.staccaDopo = "beginRtDocRefund";
        cassa()->paga(TipoPagamento::Carta);
        QVERIFY(cassa()->cambio() && cassa()->cambio()->emesso);
        QCOMPARE(cassa()->carrello().residuo().cents(), 150);
        QVERIFY2(m_messaggi.last().contains("non si ripete"), qPrintable(m_messaggi.last()));
        m_filo.staccato = false;
        cassa()->paga(TipoPagamento::Carta);
        QVERIFY(!cassa()->cambio());
        QVERIFY(cassa()->carrello().vuoto());
        QCOMPARE(contaRichieste("beginRtDocRefund"), resi + 1);
        QCOMPARE(ultima().totale.cents(), 249);
    }

    void j_annullo_e_ristampa()
    {
        cassa()->leggi("2002");
        incassa(TipoPagamento::Contanti, 229, 229);
        const auto v = ultima();
        annullaVendita(v);
        QCOMPARE(m_archivio->vendita(v.id)->stato, QStringLiteral("annullata"));
        QVERIFY(!m_op->annulla(v.id).ok);
        QVERIFY(!m_op->reso(v.id, {}).ok);
        QVERIFY(m_op->ristampaUltimo().ok);
        QVERIFY(m_rt->stampaNonFiscale({QStringLiteral("RAPPORTO DI CASSA")}).ok);
    }

    void k_risposta_persa_e_cavo_staccato()
    {
        // Scontrino uscito, risposta persa: se ne registra uno solo
        const int prima = contaRichieste("beginFiscalReceipt");
        m_filo.perdi = "beginFiscalReceipt";
        cassa()->leggi("1002");
        incassa(TipoPagamento::Contanti, 249, 249);
        QCOMPARE(contaRichieste("beginFiscalReceipt"), prima + 1);
        // Cavo staccato: niente scontrino, niente vendita, le righe restano; poi si riprova
        const auto n = m_archivio->vendite(QDate::currentDate()).size();
        m_filo.staccato = true;
        cassa()->leggi("1001");
        cassa()->paga(TipoPagamento::Carta);
        QCOMPARE(cassa()->carrello().righe().size(), 1);
        QCOMPARE(m_archivio->vendite(QDate::currentDate()).size(), n);
        QVERIFY(cassa()->avvisoRtVisibile());
        foto("registratore_staccato");
        m_filo.staccato = false;
        incassa(TipoPagamento::Carta, 189);
        QVERIFY(!cassa()->avvisoRtVisibile());
        // Annullo uscito, risposta persa: anche sulla cassa la vendita risulta annullata
        cassa()->leggi("1003");
        incassa(TipoPagamento::Contanti, 99, 99);
        const auto v = ultima();
        m_filo.perdi = "beginRtDocAnnulment";
        annullaVendita(v);
        QVERIFY2(m_archivio->vendita(v.id)->stato == QLatin1String("annullata"),
                 qPrintable(m_messaggi.value(m_messaggi.size() - 1)));
    }

    void l_prelievo()
    {
        QString errore;
        QVERIFY(!m_op->registraMovimento(QStringLiteral("prelievo"), Money::fromCents(9999999), {}, &errore));
        QVERIFY2(m_op->registraMovimento(QStringLiteral("prelievo"), Money::fromCents(5000), QStringLiteral("banca"), &errore), qPrintable(errore));
    }

    void m_chiusura_z()
    {
        const auto r = m_op->riepilogo();
        // Conti rifatti a mano dalle prove qui sopra
        const qint64 vendite = 467 + 99 + 1413 + 189 + 297 + 996 + 178 + 112 + 467 + 135 + 206 + 198 + 249 + 189
                               + 249 + 189 + 99 + 249;   // cambi
        const qint64 resi = 467 + 249 + 112 + 300 + 500 + 249 + 99;
        const qint64 annullate = 229 + 99;
        QCOMPARE(r.totaleVendite.cents(), vendite);
        QCOMPARE(r.totaleResi.cents(), resi);
        QCOMPARE(r.totaleAnnullate.cents(), annullate);
        const qint64 contanti = 467 + 99 + 500 + 78 + 112 + 467 + 135 + 198 + 249 - 467 - 112
                                + 249 - 60 + 99;   // cambi: entra la spesa, esce la differenza
        QCOMPARE(r.perPagamento[TipoPagamento::Contanti].cents(), contanti);
        QCOMPARE(r.perPagamento[TipoPagamento::Carta].cents(), 1413 + 496 + 100 + 206 + 189 - 249 - 300 - 500 + 150);
        QCOMPARE(r.perPagamento[TipoPagamento::Bancomat].cents(), 189);
        QCOMPARE(r.perPagamento[TipoPagamento::NonRiscosso].cents(), 297);
        QCOMPARE(r.contantiCassetto().cents(), 10000 + contanti - 5000);

        clic("chiusura_z");   // conferma e tutto il resto dalla finestra vera
        QVERIFY2(m_op->riepilogo().azzeramento == m_azzeramento + 1, qPrintable(m_messaggi.value(m_messaggi.size() - 1)));
        QCOMPARE(contaRichieste("printZReport"), 1);
        foto("dopo_chiusura");
        QVERIFY(sincronizza());
        QCOMPARE(m_archivio->contaDaInviare(), 0);
        QCOMPARE(m_archivio->contaDaVerificare(), 0);
        QVERIFY2(m_messaggi.filter("non sono uguali").isEmpty(), qPrintable(m_messaggi.last()));

        const auto c = riconciliazione(m_azzeramento);
        const auto testo = QJsonDocument(c).toJson();
        QCOMPARE(c.value("totale_rt").toInteger(), vendite - resi);
        QVERIFY2(c.value("quadra").toBool(), testo);
        for (const char* k : {"vendite", "resi", "annulli", "documenti"})
            QVERIFY2(c.value(QLatin1String(k) + QLatin1String("_rt")) == c.value(QLatin1String(k) + QLatin1String("_server")), testo);
        QCOMPARE(c.value("resi_rt").toInteger(), resi);
        QCOMPARE(c.value("annulli_rt").toInteger(), annullate);
    }

    void n_aliquote_della_chiusura()
    {
        verificaAliquote(m_azzeramento);
    }

    void o_giacenze()
    {
        // Venduto meno reso, in millesimi; gli annulli rimettono la merce
        const QMap<QString, qint64> usciti{{"1001", 2000 + 1000 + 3000 - 3000 + 1000 + 1000}, {"1002", 1000 + 4000 - 1000 + 1000 + 1000},
                                           {"1003", 1000 + 3000 + 3000}, {"2001", 1000 + 2000}, {"2002", 1000 + 1000},
                                           {"3001", 1000 + 1000}, {"3002", 0}};
        for (auto it = usciti.cbegin(); it != usciti.cend(); ++it)
            QVERIFY2(giacenza(it.key()) == m_giacenze[it.key()] - it.value(),
                     qPrintable(QStringLiteral("%1: %2, attesi %3").arg(it.key()).arg(giacenza(it.key())).arg(m_giacenze[it.key()] - it.value())));
    }

    void p_giorno_dopo_annullo_di_ieri_e_chiusura_persa()
    {
        // Seconda chiusura senza vendite: il registratore la rifiuta, la cassa lo dice
        const auto senza = m_op->chiusura();
        QVERIFY(!senza.ok);
        QVERIFY2(senza.errore.contains("Seconda chiusura"), qPrintable(senza.errore));

        cassa()->leggi("1002");
        incassa(TipoPagamento::Contanti, 249, 249);
        QCOMPARE(ultima().numero, 1);
        // Annullo e reso di scontrini di prima della chiusura
        VenditaLocale vecchia, daRendere;
        for (const auto& v : m_archivio->vendite(QDate::currentDate())) {
            if (v.azzeramento != m_azzeramento || v.stato != QLatin1String("completata"))
                continue;
            if (v.totale.cents() == 135)
                vecchia = v;
            if (v.totale.cents() == 198)
                daRendere = v;
        }
        annullaVendita(vecchia);
        QCOMPARE(m_archivio->vendita(vecchia.id)->stato, QStringLiteral("annullata"));
        QCOMPARE(rendi(daRendere, 0, 1, TipoPagamento::Contanti), 66);
        QCOMPARE(m_op->riepilogo().contantiCassetto().cents(), 249 - 135 - 66);

        // La Z esce ma la risposta si perde: la cassa guarda il numero di chiusure e la registra
        m_filo.perdi = "printZReport";
        const auto z = m_op->chiusura();
        QVERIFY2(z.ok, qPrintable(z.errore));
        QCOMPARE(z.fiscale.numeroAzzeramento, m_azzeramento + 1);
        QVERIFY(sincronizza());
        QCOMPARE(m_archivio->contaDaVerificare(), 0);
        // Tutte e due le chiusure quadrano: l'annullo conta nel giorno in cui è stato fatto
        for (const int a : {m_azzeramento, m_azzeramento + 1}) {
            const auto c = riconciliazione(a);
            QVERIFY2(c.value("quadra").toBool(), QJsonDocument(c).toJson());
            verificaAliquote(a);
            if (QTest::currentTestFailed())
                return;
        }
        QCOMPARE(riconciliazione(m_azzeramento + 1).value("totale_rt").toInteger(), 249 - 135 - 66);
    }

    void q_xml_ben_formati()
    {
        for (const auto& xml : m_filo.richieste) {
            QXmlStreamReader x(xml);
            while (!x.atEnd())
                x.readNext();
            QVERIFY2(!x.hasError(), xml);
        }
    }
};

QTEST_MAIN(TestGiornata)
#include "test_giornata.moc"
