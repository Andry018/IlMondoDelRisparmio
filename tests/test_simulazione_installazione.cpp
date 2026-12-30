// Simulazione di un'installazione completa, come la farà chi installa in negozio, contro il server
// di sviluppo (strumenti/server-sviluppo/avvia.ps1 -Nuovo): serve a provarla e a fare le immagini
// della guida (docs/GUIDA_INSTALLAZIONE.md).
//
//   1. Gestione sul PC dell'ufficio: prima installazione (il server si trova da solo), nome e PIN
//   2. Operatori: una cassiera (nome, PIN, ruolo)
//   3. Cassa sul PC della cassa: nome e PIN di un amministratore, CASSA2 si collega da sola, registratore
//   4. Prima vendita: la cassiera entra col PIN, scontrino in contanti con il resto
//   5. In gestione la cassa risulta collegata; poi si eliminano cassa e cassiera
//
// MDR_SCREENSHOT=cartella: un'immagine per passo (01_..., 02_...). Si salta senza server di sviluppo;
// con un database già usato (cassiera o CASSA2 esistenti) chiede di ricrearlo.

#include "dialogooperatore.h"
#include "finestracassa.h"
#include "finestragestione.h"
#include "fiscal/simulatore.h"
#include "locale/archiviolocale.h"
#include "locale/clientserver.h"
#include "locale/operazionicassa.h"
#include "locale/sincronizzatore.h"
#include "primainstallazione.h"
#include "tabellaserver.h"
#include "vistaamministrazione.h"
#include "vistacassa.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtTest>

using namespace mdr;

namespace {
const QString cassiera = QStringLiteral("Elena");
const QString pinCassiera = QStringLiteral("2468");
}

class TestSimulazioneInstallazione : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_cartella = qEnvironmentVariable("MDR_SCREENSHOT");
    int m_passo = 0;
    QStringList m_messaggi;   // nomi delle immagini delle finestre di messaggio attese, in ordine
    QStringList m_testiMessaggi;
    QTimer m_guardiano;       // chiude le finestre di messaggio (dopo la foto), come farebbe chi installa

    void foto(QWidget* w, const QString& nome)
    {
        if (m_cartella.isEmpty() || !w)
            return;
        QTest::qWait(150);   // prima si ridisegna
        w->grab().save(QStringLiteral("%1/%2_%3.png").arg(m_cartella).arg(++m_passo, 2, 10, QChar('0')).arg(nome));
    }

    void aspettaMessaggio()
    {
        const int prima = int(m_testiMessaggi.size());
        QTRY_VERIFY_WITH_TIMEOUT(m_testiMessaggi.size() > prima, 10000);
    }

    QTabWidget* schede(QWidget* finestra) { return finestra->findChild<QTabWidget*>(); }
    void apriScheda(QWidget* finestra, const QString& titolo)
    {
        auto* s = schede(finestra);
        for (int i = 0; i < s->count(); ++i)
            if (s->tabText(i).startsWith(titolo)) {
                s->setCurrentIndex(i);
                return;
            }
        QFAIL(qPrintable(QStringLiteral("scheda %1 non trovata").arg(titolo)));
    }

    // Avanti con la prima installazione fino a una pagina, provando il server da solo
    void serverEAccesso(PrimaInstallazione& guida, const QString& nome, const QString& pin, const QString& prefisso)
    {
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Benvenuto));
        foto(&guida, prefisso + QStringLiteral("_benvenuto"));
        // Il server di sviluppo è su una porta sua: in negozio è la 8000, quella che la ricerca prova
        const QUrl sviluppo(qEnvironmentVariable("MDR_SERVER_SVILUPPO"));
        if (sviluppo.port() != 8000)
            guida.findChild<QLineEdit*>("guida_server")->setText(QStringLiteral("127.0.0.1:%1").arg(sviluppo.port()));
        guida.next();
        if (sviluppo.port() != 8000)
            guida.cercaServer();
        // In negozio: la ricerca parte da sola arrivando alla pagina
        QTRY_VERIFY_WITH_TIMEOUT(guida.collegato(), 20000);
        foto(&guida, prefisso + QStringLiteral("_server_trovato"));
        guida.next();
        if (nome.isEmpty())
            return;   // gestione: nome e PIN si scrivono nella sua schermata
        QCOMPARE(guida.currentId(), int(PrimaInstallazione::Accesso));
        guida.findChild<QLineEdit*>("guida_nome")->setText(nome);
        guida.findChild<QLineEdit*>("guida_pin")->setText(pin);
        foto(&guida, prefisso + QStringLiteral("_accesso"));
        guida.next();
        QTRY_COMPARE_WITH_TIMEOUT(guida.currentId(), int(PrimaInstallazione::Cassa), 10000);
    }

private slots:
    void initTestCase()
    {
        if (qEnvironmentVariable("MDR_SERVER_SVILUPPO").isEmpty())
            QSKIP("MDR_SERVER_SVILUPPO non impostata: avviare strumenti/server-sviluppo/avvia.ps1 -Nuovo");
        if (!m_cartella.isEmpty())
            QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));   // come sui PC del negozio
        m_guardiano.setInterval(100);
        connect(&m_guardiano, &QTimer::timeout, this, [this] {
            auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!m)
                return;
            m_guardiano.stop();   // la foto aspetta: niente rientri
            m_testiMessaggi << m->text();
            foto(m, m_messaggi.isEmpty() ? QStringLiteral("messaggio") : m_messaggi.takeFirst());
            if (auto* si = m->findChild<QPushButton*>("conferma_si"))
                si->click();
            else
                m->accept();
            m_guardiano.start();
        });
        m_guardiano.start();
    }

    void installazione_completa()
    {
        // ---------------------------------------------------------------- 1. Gestione in ufficio
        PrimaInstallazione guidaGestione(Postazione::Gestione, Impostazioni{});
        guidaGestione.resize(640, 520);
        guidaGestione.show();
        serverEAccesso(guidaGestione, {}, {}, QStringLiteral("gestione"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(guidaGestione.currentId(), int(PrimaInstallazione::Fine));
        foto(&guidaGestione, QStringLiteral("gestione_pronta"));
        guidaGestione.accept();
        const Impostazioni impGestione = guidaGestione.impostazioni();
        QVERIFY(!impGestione.apiKey.isEmpty());

        ArchivioLocale archivioGestione(m_dir.filePath("gestione.db"));
        QVERIFY(archivioGestione.apri());
        FinestraGestione gestione(archivioGestione, impGestione, m_dir.filePath("gestione.ini"), QStringLiteral("simulazione"));
        gestione.resize(1280, 800);
        gestione.show();
        QSignalSpy verificato(&gestione, &FinestraGestione::accessoVerificato);
        foto(&gestione, QStringLiteral("gestione_nome"));
        gestione.findChild<QLineEdit*>("accesso_nome")->setText(QStringLiteral("Andrea (amministratore)"));
        gestione.findChild<QPushButton*>("accesso_avanti")->click();
        gestione.findChild<QLineEdit*>("accesso_pin")->setText(QStringLiteral("1111"));
        foto(&gestione, QStringLiteral("gestione_accesso"));
        gestione.findChild<QPushButton*>("accesso_entra")->click();
        QTRY_VERIFY_WITH_TIMEOUT(gestione.ruolo() == QLatin1String("amministratore"), 10000);

        // ---------------------------------------------------------------- 2. Operatori e casse
        apriScheda(&gestione, QStringLiteral("Operatori"));
        auto* casse = gestione.findChild<TabellaServer*>("casse");
        QVERIFY(casse);
        QTRY_VERIFY_WITH_TIMEOUT(!casse->righe().isEmpty(), 10000);
        const auto operatori = gestione.findChild<TabellaServer*>("operatori");
        QTRY_VERIFY_WITH_TIMEOUT(!operatori->righe().isEmpty(), 10000);
        for (const auto& o : operatori->righe())
            if (o.toObject().value("nome").toString() == cassiera)
                QSKIP("Database già usato da una simulazione: ricrearlo con avvia.ps1 -Nuovo");
        for (const auto& c : casse->righe())
            if (c.toObject().value("id").toString() == QLatin1String("CASSA2"))
                QSKIP("Database già usato da una simulazione: ricrearlo con avvia.ps1 -Nuovo");
        foto(&gestione, QStringLiteral("operatori"));

        // Nuova cassiera: nome, PIN e ruolo
        QTimer::singleShot(0, this, [this] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d && d->objectName() == QLatin1String("dialogo_nuovo_utente"));
            auto* salva = d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save);
            d->findChild<QLineEdit*>("utente_nome")->setText(cassiera);
            d->findChild<QLineEdit*>("utente_pin")->setText(pinCassiera);
            d->findChild<QLineEdit*>("utente_pin_ancora")->setText(QStringLiteral("9999"));
            salva->click();   // PIN diversi: resta aperta e lo dice
            QVERIFY(d->isVisible());
            QVERIFY(d->findChild<QLabel*>("dialogo_errore")->text().contains("non sono uguali"));
            d->findChild<QLineEdit*>("utente_pin_ancora")->setText(pinCassiera);
            d->findChild<QLabel*>("dialogo_errore")->hide();
            auto* ruolo = d->findChild<QComboBox*>("utente_ruolo");
            ruolo->setCurrentIndex(ruolo->findData(QStringLiteral("cassiere")));
            foto(d, QStringLiteral("nuovo_utente"));
            salva->click();
        });
        gestione.findChild<QPushButton*>("nuovo_utente")->click();
        const auto riga = [](TabellaServer* tabella, const QString& campo, const QString& valore) {
            const auto righe = tabella->righe();
            for (int i = 0; i < righe.size(); ++i)
                if (righe[i].toObject().value(campo).toString() == valore)
                    return i;
            return -1;
        };
        QTRY_VERIFY_WITH_TIMEOUT(riga(operatori, "nome", cassiera) >= 0, 10000);
        foto(&gestione, QStringLiteral("utente_creato"));

        // ---------------------------------------------------------------- 3. Cassa sul suo PC
        PrimaInstallazione guidaCassa(Postazione::Cassa, Impostazioni{});
        guidaCassa.impostaProvaRt([](const QString& indirizzo) {
            EsitoProvaRt e;   // il registratore del negozio, in addestramento per la prova
            e.ok = indirizzo == QLatin1String("192.168.1.50");
            e.matricola = QStringLiteral("99MEY012345");
            e.descrizione = QStringLiteral("Custom K3-F RT");
            e.addestramento = true;
            e.errore = QStringLiteral("nessuna risposta");
            return e;
        });
        guidaCassa.resize(640, 520);
        guidaCassa.show();
        serverEAccesso(guidaCassa, QStringLiteral("Andrea (amministratore)"), QStringLiteral("1111"), QStringLiteral("cassa"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(guidaCassa.findChild<QLineEdit*>("guida_terminale")->text(), QStringLiteral("CASSA2"));   // proposta
        auto* connessione = guidaCassa.findChild<QComboBox*>("guida_rt_connessione");
        connessione->setCurrentIndex(connessione->findData(int(ConnessioneRt::Rete)));
        guidaCassa.findChild<QLineEdit*>("guida_rt_indirizzo")->setText(QStringLiteral("192.168.1.50"));
        guidaCassa.findChild<QPushButton*>("guida_prova_rt")->click();
        QTRY_VERIFY_WITH_TIMEOUT(guidaCassa.findChild<QLabel*>("guida_stato_rt")->text().contains("99MEY012345"), 5000);
        foto(&guidaCassa, QStringLiteral("cassa_registratore"));
        guidaCassa.next();
        QTRY_COMPARE_WITH_TIMEOUT(guidaCassa.currentId(), int(PrimaInstallazione::Fine), 10000);
        foto(&guidaCassa, QStringLiteral("cassa_pronta"));
        guidaCassa.accept();
        const Impostazioni impCassa = guidaCassa.impostazioni();
        QCOMPARE(impCassa.terminale, QStringLiteral("CASSA2"));
        QVERIFY(!impCassa.refreshToken.isEmpty());   // si collega da sola da qui in poi

        // ---------------------------------------------------------------- 4. Prima vendita
        ArchivioLocale archivioCassa(m_dir.filePath("cassa.db"));
        QVERIFY(archivioCassa.apri());
        StampanteSimulata rt;
        rt.riprendi(200000 + int(QDateTime::currentSecsSinceEpoch() % 100000), 0, {});   // numeri RT unici sul server
        OperazioniCassa op(archivioCassa, rt, impCassa.terminale);
        FinestraCassa cassa(archivioCassa, op, impCassa, m_dir.filePath("cassa.ini"), QStringLiteral("simulazione"));
        cassa.resize(1024, 768);   // il POS
        cassa.show();
        auto* client = cassa.findChild<ClientServer*>();
        auto* sync = cassa.findChild<Sincronizzatore*>();
        QVERIFY(client->autenticato());
        QTRY_VERIFY_WITH_TIMEOUT(archivioCassa.contaOperatori() >= 5 && !sync->inCorso(), 20000);   // la cassiera nuova è arrivata
        QVERIFY(archivioCassa.cerca("1001"));

        // La cassiera entra col suo nome e PIN alla prima vendita
        QTimer::singleShot(0, this, [this] {
            auto* d = qobject_cast<DialogoOperatore*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QVERIFY(d->prova(cassiera, pinCassiera));
            foto(d, QStringLiteral("cassa_pin"));
            d->accept();
        });
        cassa.cassa()->leggi("2*1001");
        cassa.cassa()->leggi("1002");
        QVERIFY(!cassa.cassa()->carrello().vuoto());
        foto(&cassa, QStringLiteral("cassa_scontrino"));
        cassa.cassa()->paga(TipoPagamento::Contanti, Money::fromCents(1000));
        QVERIFY(cassa.cassa()->carrello().vuoto());
        foto(&cassa, QStringLiteral("cassa_resto"));
        QSignalSpy terminata(sync, &Sincronizzatore::terminata);
        sync->sincronizza();
        QVERIFY(terminata.wait(10000));
        QTRY_COMPARE_WITH_TIMEOUT(archivioCassa.contaDaInviare(), 0, 10000);

        // ---------------------------------------------------------------- 5. In gestione
        apriScheda(&gestione, QStringLiteral("Operatori"));
        gestione.findChild<VistaOperatori*>()->aggiorna();
        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(casse->righe().cbegin(), casse->righe().cend(), [](const QJsonValue& c) {
                                     const auto o = c.toObject();
                                     return o.value("id").toString() == QLatin1String("CASSA2")
                                         && !o.value("ultimo_contatto").isNull();
                                 }),
                                 10000);
        foto(&gestione, QStringLiteral("cassa_collegata"));

        // Si elimina la cassa: le vendite restano, il suo PC non entra più
        const auto scegli = [](TabellaServer* tabella, int r) { tabella->tabella()->selectRow(r); };
        scegli(casse, riga(casse, "id", QStringLiteral("CASSA2")));
        m_messaggi << QStringLiteral("elimina_cassa");
        gestione.findChild<QPushButton*>("elimina_cassa")->click();
        QTRY_VERIFY_WITH_TIMEOUT(riga(casse, "id", QStringLiteral("CASSA2")) < 0, 10000);
        QVERIFY(m_testiMessaggi.last().contains("CASSA2"));

        // Si elimina la cassiera: via dalla gestione
        scegli(operatori, riga(operatori, "nome", cassiera));
        m_messaggi << QStringLiteral("elimina_utente");
        gestione.findChild<QPushButton*>("elimina_utente")->click();
        QTRY_VERIFY_WITH_TIMEOUT(riga(operatori, "nome", cassiera) < 0, 10000);
        // Sé stessi no: lo dice il server
        QTRY_VERIFY_WITH_TIMEOUT(riga(operatori, "nome", QStringLiteral("Andrea (amministratore)")) >= 0, 10000);
        scegli(operatori, riga(operatori, "nome", QStringLiteral("Andrea (amministratore)")));
        gestione.findChild<QPushButton*>("elimina_utente")->click();
        QTRY_VERIFY_WITH_TIMEOUT(m_testiMessaggi.last().contains("con cui si è entrati"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(riga(operatori, "nome", QStringLiteral("Andrea (amministratore)")) >= 0, 10000);
    }
};

QTEST_MAIN(TestSimulazioneInstallazione)
#include "test_simulazione_installazione.moc"
