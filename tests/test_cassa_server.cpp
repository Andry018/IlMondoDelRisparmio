// Prova di mdr-cassa contro il server di sviluppo (strumenti/server-sviluppo/avvia.ps1), come in
// negozio: account del terminale CASSA1, operatore con nome e PIN, vendita, chiusura Z.
// Si salta se MDR_SERVER_SVILUPPO non è impostata (vedi test_gestione_server.cpp).

#include "dialogofattura.h"
#include "dialogooperatore.h"
#include "finestracassa.h"
#include "core/codicefiscale.h"
#include "fiscal/simulatore.h"
#include "locale/archiviolocale.h"
#include "locale/clientserver.h"
#include "locale/operazionicassa.h"
#include "locale/sincronizzatore.h"
#include "vistacassa.h"

#include <QApplication>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace mdr;

class TestCassaServer : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<ArchivioLocale> m_archivio;
    std::unique_ptr<StampanteSimulata> m_rt;
    std::unique_ptr<OperazioniCassa> m_op;
    std::unique_ptr<FinestraCassa> m_finestra;

    ClientServer& client() { return *m_finestra->findChild<ClientServer*>(); }
    Sincronizzatore& sync() { return *m_finestra->findChild<Sincronizzatore*>(); }

    bool sincronizza()
    {
        QSignalSpy terminata(&sync(), &Sincronizzatore::terminata);
        sync().sincronizza();
        return terminata.wait(10000) && terminata.first()[0].toBool();
    }

    QJsonArray leggi(const QString& risorsa)
    {
        QJsonArray righe;
        bool fatto = false;
        client().leggi(risorsa, [&](const RispostaServer& r) {
            righe = r.json().array();
            fatto = true;
        });
        for (int i = 0; i < 500 && !fatto; ++i)
            QTest::qWait(10);
        return righe;
    }

private slots:
    void init()
    {
        if (qEnvironmentVariable("MDR_SERVER_SVILUPPO").isEmpty())
            QSKIP("MDR_SERVER_SVILUPPO non impostata: avviare strumenti/server-sviluppo/avvia.ps1");
    }

    void cleanup()
    {
        m_finestra.reset();
        m_op.reset();
        m_rt.reset();
        m_archivio.reset();
    }

    void vendita_con_operatore_e_chiusura_che_quadra()
    {
        m_archivio = std::make_unique<ArchivioLocale>(QStringLiteral(":memory:"));
        QVERIFY(m_archivio->apri());
        // Un azzeramento lontano da quelli dei dati di prova (numeri RT unici sul server).
        const int azzeramento = 100 + QDateTime::currentSecsSinceEpoch() % 100000;
        m_rt = std::make_unique<StampanteSimulata>();
        m_rt->riprendi(azzeramento, 0, {});
        m_op = std::make_unique<OperazioniCassa>(*m_archivio, *m_rt, QStringLiteral("CASSA1"));
        Impostazioni imp;
        imp.server = qEnvironmentVariable("MDR_SERVER_SVILUPPO");
        imp.apiKey = qEnvironmentVariable("MDR_CHIAVE_SVILUPPO");
        imp.terminale = QStringLiteral("CASSA1");
        m_finestra = std::make_unique<FinestraCassa>(*m_archivio, *m_op, imp, m_dir.filePath("cassa.ini"),
                                                     QStringLiteral("prova"));
        m_finestra->show();

        // Account del terminale: scarica articoli e operatori con PIN.
        QSignalSpy accesso(&client(), &ClientServer::accessoRiuscito);
        client().accedi(QStringLiteral("cassa1@negozio.lan"), QStringLiteral("prova"));
        QVERIFY(accesso.wait(5000));
        QTest::qWait(500);   // la finestra avvia da sé una sincronizzazione dopo l'accesso
        QTRY_VERIFY_WITH_TIMEOUT(!sync().inCorso(), 10000);
        QVERIFY(sincronizza());
        // I 4 dei dati di prova (più quelli che la simulazione dell'installazione può aver creato)
        QVERIFY(m_archivio->contaOperatori() >= 4);
        QVERIFY(m_archivio->cerca("1001"));

        // Prima vendita: la cassa chiede l'operatore (PIN sbagliato, poi giusto).
        bool chiesto = false;
        QTimer::singleShot(0, this, [&chiesto] {
            auto* d = qobject_cast<DialogoOperatore*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QVERIFY(!d->prova("Sara (cassiera)", "0000"));
            QVERIFY(d->prova("Sara (cassiera)", "3333"));
            d->accept();
            chiesto = true;
        });
        auto* cassa = m_finestra->cassa();
        cassa->leggi("2*1001");
        QVERIFY(chiesto);
        QCOMPARE(m_op->operatore().toString(QUuid::WithoutBraces), QStringLiteral("00000000-0000-0000-00de-0000000000a3"));
        QCOMPARE(cassa->carrello().totale().cents(), 378);
        cassa->paga(TipoPagamento::Carta);
        QVERIFY(cassa->carrello().vuoto());

        // Fattura dello scontrino appena fatto, con un cliente nuovo: la cassa manda prima la vendita
        QCOMPARE(m_archivio->contaDaInviare(), 1);
        const QUuid venduta = m_archivio->vendite(QDate::currentDate()).first().id;
        // Partita IVA diversa a ogni giro, con la sua cifra di controllo
        QString piva = QString::number(1000000000 + QDateTime::currentSecsSinceEpoch() % 899999999).left(10);
        for (int k = 0; k < 10; ++k)
            if (codiceFiscaleValido(piva.left(10) + QString::number(k))) {
                piva = piva.left(10) + QString::number(k);
                break;
            }
        QCOMPARE(piva.size(), 11);
        QString numero, secondo;
        int giro = 0;
        m_finestra->eseguiFattura = [&](QDialog& finestra) {
            auto* d = qobject_cast<DialogoFattura*>(&finestra);
            if (!d)
                return int(QDialog::Accepted);   // "Fattura N"
            auto campo = [d](const char* nome) { return d->findChild<QLineEdit*>(QLatin1String(nome)); };
            auto* messaggio = d->findChild<QLabel*>("fattura_messaggio");
            auto* emetti = d->findChild<QPushButton*>("fattura_emetti");
            auto* elenco = d->findChild<QListWidget*>("fattura_clienti");
            auto foto = [d](const char* nome) {
                if (const auto cartella = qEnvironmentVariable("MDR_SCREENSHOT"); !cartella.isEmpty()) {
                    d->show();
                    QTest::qWait(80);
                    d->grab().save(cartella + QLatin1Char('/') + QLatin1String(nome));
                }
            };
            [&] { QTRY_VERIFY_WITH_TIMEOUT(elenco->count() > 0, 8000); }();   // la cassa può leggere i clienti
            if (++giro == 1) {
                foto("fattura_cerca.png");
                d->findChild<QPushButton*>("fattura_nuovo")->click();
                campo("fattura_ragione_sociale")->setText("Bar della Prova Srl");
                campo("fattura_partita_iva")->setText(piva);
                campo("fattura_indirizzo")->setText("Via Roma 1");
                campo("fattura_comune")->setText("Napoli");
                campo("fattura_provincia")->setText("na");
                d->salvaNuovo();
                [&] { QVERIFY(messaggio->text().contains("CAP")); }();
                campo("fattura_cap")->setText("80100");
                foto("fattura_nuovo.png");
                d->salvaNuovo();
            } else {
                campo("fattura_cerca")->setText(piva);   // il cliente salvato si ritrova
                [&] { QTRY_VERIFY_WITH_TIMEOUT(elenco->count() == 1 && elenco->item(0)->text().contains("Bar della Prova"), 8000); }();
                emit elenco->itemClicked(elenco->item(0));
            }
            [&] { QTRY_VERIFY2_WITH_TIMEOUT(emetti->isEnabled(), qPrintable(messaggio->text()), 8000); }();
            foto("fattura_pronta.png");
            emetti->click();
            if (giro == 1) {
                [&] { QTRY_VERIFY2_WITH_TIMEOUT(d->result() == QDialog::Accepted, qPrintable(messaggio->text()), 15000); }();
                numero = d->numero();
                return d->result();
            }
            [&] { QTRY_VERIFY_WITH_TIMEOUT(messaggio->text().contains("fatturata"), 8000); }();
            secondo = messaggio->text();
            return int(QDialog::Rejected);
        };
        m_finestra->fattura();
        QVERIFY2(numero.contains(QLatin1Char('/')), qPrintable(numero));
        QCOMPARE(m_archivio->contaDaInviare(), 0);
        const auto fatture = leggi(QStringLiteral("v_fatture?select=totale,cliente,stato&vendita_id=eq.") + venduta.toString(QUuid::WithoutBraces));
        QCOMPARE(fatture.size(), 1);
        QCOMPARE(fatture[0].toObject().value("totale").toInteger(), 378);
        QCOMPARE(fatture[0].toObject().value("cliente").toString(), QStringLiteral("Bar della Prova Srl"));
        // Una seconda volta il server la rifiuta e la cassa lo dice
        m_finestra->fattura(venduta);
        QVERIFY(secondo.contains(numero));

        // Chiusura Z (dal servizio: il dialogo di conferma è provato in test_cassa).
        QVERIFY(m_op->chiusura().ok);
        QCOMPARE(m_archivio->contaDaInviare(), 1);   // la chiusura (la vendita è partita con la fattura)
        QVERIFY(sincronizza());
        QCOMPARE(m_archivio->contaDaInviare(), 0);
        QCOMPARE(m_archivio->contaDaVerificare(), 0);

        // Sul server: vendita della cassiera, chiusura che quadra.
        const auto vendite = leggi(QStringLiteral("vendite?select=operatore_id,totale&rt_matricola=eq.99SIM000001&rt_azzeramento=eq.%1")
                                       .arg(azzeramento));
        QCOMPARE(vendite.size(), 1);
        QCOMPARE(vendite[0].toObject().value("operatore_id").toString(), QStringLiteral("00000000-0000-0000-00de-0000000000a3"));
        const auto chiusure = leggi(QStringLiteral("v_riconciliazione_chiusure?rt_azzeramento=eq.%1").arg(azzeramento));
        QCOMPARE(chiusure.size(), 1);
        const auto c = chiusure[0].toObject();
        QCOMPARE(c.value("totale_rt").toInteger(), 378);
        QCOMPARE(c.value("totale_server").toInteger(), 378);
        QCOMPARE(c.value("documenti_rt").toInt(), 1);
        QVERIFY2(c.value("quadra").toBool(), qPrintable(QJsonDocument(c).toJson()));
    }
};

QTEST_MAIN(TestCassaServer)
#include "test_cassa_server.moc"
