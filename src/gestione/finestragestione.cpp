#include "finestragestione.h"

#include "locale/clientserver.h"
#include "locale/ricercaserver.h"
#include "locale/sincronizzatore.h"
#include "paginaaccesso.h"
#include "vistaamministrazione.h"
#include "vistaarticoli.h"
#include "vistaarticoliserver.h"
#include "vistaclienti.h"
#include "cercaovunque.h"
#include "vistacruscotto.h"
#include "vistaetichette.h"
#include "vistaordini.h"
#include "vistafatture.h"
#include "vistacontrolli.h"
#include "vistamagazzino.h"
#include "vistapalmare.h"
#include "vistapromozioni.h"
#include "vistareport.h"
#include "stile.h"

#include "vistaimpostazioni.h"

#include <QShortcut>
#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QJsonArray>
#include <QLabel>
#include <QMenu>
#include <QNetworkInterface>
#include <QUrl>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace mdr {

namespace {

const QString kNomi = QStringLiteral("accesso/nomi");
const QString kPrimoAnno = QStringLiteral("accesso/primo_anno");

// Risposta di una RPC che restituisce un valore semplice ("responsabile", null, 42...).
QString scalare(const RispostaServer& r)
{
    QString t = QString::fromUtf8(r.corpo).trimmed();
    if (t == QLatin1String("null"))
        return {};
    if (t.startsWith(QLatin1Char('"')) && t.endsWith(QLatin1Char('"')))
        t = t.mid(1, t.size() - 2);
    return t;
}

} // namespace

FinestraGestione::FinestraGestione(ArchivioLocale& archivio, Impostazioni impostazioni, QString fileImpostazioni,
                                   QString infoPostazione, QWidget* parent)
    : FinestraBase(Postazione::Gestione, archivio, impostazioni, std::move(fileImpostazioni),
                   std::move(infoPostazione), parent)
    , m_email(impostazioni.email)
{
    setWindowTitle(QStringLiteral("Mondo del Risparmio — Gestione"));
    installaIconeTasti();   // icone disegnate sui tasti secondo il testo, come in cassa
    installaTabelleComode();

    m_cruscotto = new VistaCruscotto(client(), schede());
    // Articoli: sul server se c'è, altrimenti nell'archivio locale (prove senza server).
    m_paginaArticoli = new QStackedWidget(schede());
    m_articoli = new VistaArticoli(archivio, m_paginaArticoli);
    m_articoliServer = new VistaArticoliServer(client(), m_paginaArticoli);
    m_paginaArticoli->addWidget(m_articoli);
    m_paginaArticoli->addWidget(m_articoliServer);
    m_magazzino = new VistaMagazzino(client(), schede());
    m_etichette = new VistaEtichette(client(), schede());
    m_promozioni = new VistaPromozioni(client(), schede());
    m_ordini = new VistaOrdini(client(), schede());
    m_report = new VistaReport(client(), schede());
    m_fatture = new VistaFatture(client(), schede());
    m_clienti = new VistaClienti(client(), schede());
    m_fornitori = new VistaFornitori(client(), schede());
    m_chiusure = new VistaChiusure(client(), schede());
    m_resi = new VistaResi(client(), schede());
    m_operatori = new VistaOperatori(client(), schede());
    m_negozio = new VistaNegozio(client(), schede());
    m_vistaServer = {m_cruscotto, m_magazzino, m_ordini, m_etichette, m_promozioni, m_report, m_fatture, m_clienti, m_fornitori,
                     m_chiusure, m_resi, m_operatori, m_negozio};
    // In alto quelle di ogni giorno, senza titolo; le altre a gruppi
    aggiungiScheda(m_cruscotto, QStringLiteral("Cruscotto"), QStringLiteral("cruscotto"));
    aggiungiScheda(m_report, QStringLiteral("Vendite"), QStringLiteral("vendite"));
    aggiungiScheda(m_paginaArticoli, QStringLiteral("Articoli"), QStringLiteral("articoli"));
    aggiungiScheda(m_magazzino, QStringLiteral("Magazzino"), QStringLiteral("magazzino"));
    aggiungiScheda(m_etichette, QStringLiteral("Etichette"), QStringLiteral("etichette"));
    const QString merce = QStringLiteral("Merce"), conti = QStringLiteral("Clienti e conti"),
                  negozio = QStringLiteral("Negozio e programma");
    aggiungiScheda(m_ordini, QStringLiteral("Ordini"), QStringLiteral("ordini"), merce);
    aggiungiScheda(m_fornitori, QStringLiteral("Fornitori"), QStringLiteral("fornitori"), merce);
    aggiungiScheda(m_promozioni, QStringLiteral("Promozioni"), QStringLiteral("promozioni"), merce);
    aggiungiScheda(m_fatture, QStringLiteral("Fatture"), QStringLiteral("fatture"), conti);
    aggiungiScheda(m_clienti, QStringLiteral("Clienti"), QStringLiteral("clienti"), conti);
    aggiungiScheda(m_chiusure, QStringLiteral("Chiusure"), QStringLiteral("chiusure"), conti);
    aggiungiScheda(m_resi, QStringLiteral("Resi da verificare"), QStringLiteral("resi"), conti);
    aggiungiScheda(m_operatori, QStringLiteral("Operatori"), QStringLiteral("operatori"), negozio);
    aggiungiScheda(m_negozio, QStringLiteral("Negozio"), QStringLiteral("negozio"), negozio);
    // QR per collegare i palmari: non serve l'accesso, solo server e chiave delle Impostazioni
    m_palmare = new VistaPalmare(schede());
    m_palmare->impostazioni(impostazioni);
    aggiungiScheda(m_palmare, QStringLiteral("Palmare"), QStringLiteral("palmare"), negozio);

    m_statoAccesso = new QLabel(this);
    statusBar()->addPermanentWidget(m_statoAccesso);
    m_tastoAnno = new QPushButton(this);
    m_tastoAnno->setObjectName("cambia_anno");
    m_tastoAnno->setToolTip(QStringLiteral("Guardare le vendite, le fatture e le chiusure di un altro anno"));
    m_tastoAnno->setMenu(new QMenu(m_tastoAnno));
    m_tastoAnno->hide();
    statusBar()->addPermanentWidget(m_tastoAnno);
    m_esci = new QPushButton(QStringLiteral("Esci / cambia utente"), this);
    m_esci->setObjectName("cambia_utente");
    m_esci->hide();
    statusBar()->addPermanentWidget(m_esci);
    connect(m_esci, &QPushButton::clicked, this, [this] { client().esci(); });

    // Accesso davanti alle schede
    const QString ultimo = ClientServer::nomeAccount(impostazioni.email);
    m_nomi = QSettings(FinestraBase::fileImpostazioni(), QSettings::IniFormat).value(kNomi).toStringList();
    if (m_nomi.isEmpty() && !ultimo.isEmpty())
        m_nomi << ultimo;
    m_accesso = new PaginaAccesso(m_nomi, ultimo, this);
    connect(m_operatori, &VistaOperatori::utentiGestione, this, [this](const QStringList& nomi) {
        if (!nomi.isEmpty())
            ricordaNomi(nomi);
    });
    m_pila = new QStackedWidget(this);
    takeCentralWidget();
    m_pila->addWidget(m_accesso);
    // Sopra le schede, solo negli anni passati: si vede sempre che non si sta guardando oggi
    m_dentro = new QWidget(this);
    auto* dentro = new QVBoxLayout(m_dentro);
    dentro->setContentsMargins(0, 0, 0, 0);
    dentro->setSpacing(0);
    m_avvisoAnno = new QFrame(m_dentro);
    m_avvisoAnno->setObjectName("avviso_anno");
    m_avvisoAnno->setStyleSheet(QStringLiteral("#avviso_anno { background: #fff3cd; border-bottom: 1px solid #e0b84c; }"
                                               "#avviso_anno QLabel { color: #5c4400; font-weight: 600; }"));
    auto* rigaAnno = new QHBoxLayout(m_avvisoAnno);
    rigaAnno->setContentsMargins(14, 6, 14, 6);
    m_testoAnno = new QLabel(m_avvisoAnno);
    m_testoAnno->setObjectName("testo_anno");
    rigaAnno->addWidget(m_testoAnno, 1);
    m_tornaAnno = new QPushButton(m_avvisoAnno);
    m_tornaAnno->setObjectName("torna_anno");
    rigaAnno->addWidget(m_tornaAnno);
    connect(m_tornaAnno, &QPushButton::clicked, this, [this] { impostaAnno(0); });
    m_avvisoAnno->hide();
    dentro->addWidget(m_avvisoAnno);
    m_cerca = new CercaOvunque(client(), m_dentro, m_dentro);
    m_cerca->hide();
    dentro->addWidget(m_cerca);
    connect(m_cerca, &CercaOvunque::scelto, this, &FinestraGestione::apriTrovato);
    connect(new QShortcut(QKeySequence(Qt::Key_F3), this), &QShortcut::activated, this, [this] {
        if (m_cerca->isVisible())
            m_cerca->vaiAllaCasella();
    });
    connect(m_report, &VistaReport::articoloRichiesto, this,
            [this](const QString& codice) { apriTrovato(QStringLiteral("articolo"), {{"codice", codice}}); });
    dentro->addWidget(schede(), 1);
    schede()->show();   // takeCentralWidget lo nasconde
    m_pila->addWidget(m_dentro);
    m_pila->setCurrentWidget(client().configurato() ? static_cast<QWidget*>(m_accesso) : m_dentro);
    m_primoAnno = QSettings(FinestraBase::fileImpostazioni(), QSettings::IniFormat).value(kPrimoAnno).toInt();
    mostraAnni();
    setCentralWidget(m_pila);
    m_accesso->prepara();
    m_sonda = new RicercaServer(this);
    m_riprovaSonda = new QTimer(this);
    m_riprovaSonda->setSingleShot(true);
    connect(m_riprovaSonda, &QTimer::timeout, this, &FinestraGestione::sondaServer);
    connect(m_sonda, &RicercaServer::presentazione, this,
            [this](const QUrl&, const QString& chiave, const QString&) { serverSondato(!chiave.isEmpty()); });
    connect(m_accesso, &PaginaAccesso::accessoRichiesto, this,
            [this](const QString& nome, const QString& pin) {
        m_nomeScritto = nome;
        client().accediConPin(nome, pin);
    });
    connect(&client(), &ClientServer::accessoFallito, m_accesso, &PaginaAccesso::mostraErrore);
    connect(m_accesso, &PaginaAccesso::impostazioniRichieste, this, [this] {
        m_soloImpostazioni = true;
        schede()->tabBar()->hide();   // prima dell'accesso niente menu: solo le impostazioni
        m_pila->setCurrentWidget(m_dentro);
        schede()->setCurrentWidget(vistaImpostazioni());
    });
    connect(vistaImpostazioni(), &VistaImpostazioni::accessoRichiesto, this, &FinestraGestione::mostraAccesso);

    completa();
    m_articoli->aggiorna();

    connect(&client(), &ClientServer::accessoRiuscito, this, [this](const QString& email) {
        m_email = email;
        verificaAccesso();
    });
    connect(&client(), &ClientServer::sessioneScaduta, this, &FinestraGestione::verificaAccesso);
    connect(&client(), &ClientServer::refreshTokenCambiato, this, [this](const QString& token) {
        if (token.isEmpty())
            verificaAccesso();   // uscita o sessione revocata
    });
    QTimer::singleShot(0, this, &FinestraGestione::verificaAccesso);

    // Avviso: fatture in entrata e ricevimenti dal palmare che aspettano un controllo
    auto* avvisi = new QTimer(this);
    avvisi->setInterval(2 * 60 * 1000);
    connect(avvisi, &QTimer::timeout, this, &FinestraGestione::aggiornaAvvisi);
    // Sul PC del server la gestione resta aperta la notte: a mezzanotte cambia il giorno, a Capodanno l'anno
    connect(avvisi, &QTimer::timeout, this, [this] { giornoNuovo(QDate::currentDate()); });
    avvisi->start();
    connect(m_magazzino, &VistaMagazzino::cambiato, this, &FinestraGestione::aggiornaAvvisi);
    // Prezzi da rivedere dopo i carichi: numero sulla scheda Articoli, ricalcolo dal magazzino
    connect(m_articoliServer, &VistaArticoliServer::prezziDaRivedere, this, [this](int n) {
        const int i = schede()->indexOf(m_paginaArticoli);
        schede()->setTabText(i, n ? QStringLiteral("Articoli (%1)").arg(n) : QStringLiteral("Articoli"));
        schede()->setTabToolTip(i, n ? QStringLiteral("%1 prezzi da rivedere: il costo è salito con un carico").arg(n) : QString());
    });
    connect(m_ordini, &VistaOrdini::cambiato, this, [this](int n) {
        schede()->setTabText(schede()->indexOf(m_ordini), n ? QStringLiteral("Ordini (%1)").arg(n) : QStringLiteral("Ordini"));
        schede()->setTabToolTip(schede()->indexOf(m_ordini), n ? QStringLiteral("%1 ordini da mandare o in arrivo").arg(n) : QString());
    });
    connect(m_promozioni, &VistaPromozioni::cambiato, this, [this](int n) {
        schede()->setTabText(schede()->indexOf(m_promozioni), n ? QStringLiteral("Promozioni (%1)").arg(n) : QStringLiteral("Promozioni"));
        schede()->setTabToolTip(schede()->indexOf(m_promozioni), n ? QStringLiteral("%1 promozioni in corso").arg(n) : QString());
    });
    connect(m_etichette, &VistaEtichette::cambiato, this, [this](int n) {
        schede()->setTabText(schede()->indexOf(m_etichette), n ? QStringLiteral("Etichette (%1)").arg(n) : QStringLiteral("Etichette"));
    });
    // Dal cruscotto alla scheda dove si fa la cosa
    connect(m_cruscotto, &VistaCruscotto::apri, this, [this](const QString& dove) {
        if (dove == QLatin1String("prezzi")) {
            schede()->setCurrentWidget(m_paginaArticoli);
            m_articoliServer->ricalcolaPrezzi({{"solo_da_rivedere", true}});
            m_cruscotto->aggiorna();
            return;
        }
        QWidget* scheda = dove == QLatin1String("resi")       ? static_cast<QWidget*>(m_resi)
                        : dove == QLatin1String("chiusure")   ? static_cast<QWidget*>(m_chiusure)
                        : dove == QLatin1String("vendite")    ? static_cast<QWidget*>(m_report)
                        : dove == QLatin1String("fatture")    ? static_cast<QWidget*>(m_fatture)
                        : dove == QLatin1String("etichette")  ? static_cast<QWidget*>(m_etichette)
                                                              : static_cast<QWidget*>(m_magazzino);
        schede()->setCurrentWidget(scheda);
    });
    m_fatture->impostaFileImpostazioni(FinestraBase::fileImpostazioni());
    connect(m_fatture, &VistaFatture::controllaFattura, this, [this](const QString& id) {
        schede()->setCurrentWidget(m_magazzino);
        m_magazzino->controllaFattura(id);
    });
    connect(m_magazzino, &VistaMagazzino::rivediPrezzi, this, [this](const QJsonObject& filtro) {
        schede()->setCurrentWidget(m_paginaArticoli);
        m_articoliServer->ricalcolaPrezzi(filtro);
    });
}

void FinestraGestione::aggiornaAvvisi()
{
    const int i = schede()->indexOf(m_magazzino);
    const bool controlla = m_ruolo == QLatin1String("amministratore") || m_ruolo == QLatin1String("responsabile");
    if (!controlla) {
        schede()->setTabText(i, QStringLiteral("Magazzino"));
        schede()->setTabText(schede()->indexOf(m_paginaArticoli), QStringLiteral("Articoli"));
        return;
    }
    m_articoliServer->contaDaRivedere();
    QPointer<FinestraGestione> io(this);
    client().leggi(QStringLiteral("v_fatture_passive_da_caricare?select=id,carico_proposto_id"), [io, i](const RispostaServer& f) {
        if (!io || !f.ok())
            return;
        int fatture = 0, ricevute = 0;
        for (const auto& v : f.json().array())
            (v.toObject().value("carico_proposto_id").isNull() ? fatture : ricevute)++;
        io->client().leggi(QStringLiteral("v_carichi_da_approvare?select=id&fattura_passiva_id=is.null"),
                           [io, i, fatture, ricevute](const RispostaServer& c) {
            if (!io)
                return;
            const int altri = c.ok() ? int(c.json().array().size()) : 0;
            const int totale = fatture + ricevute + altri;
            io->schede()->setTabText(i, totale ? QStringLiteral("Magazzino (%1)").arg(totale) : QStringLiteral("Magazzino"));
            io->schede()->setTabToolTip(i, totale ? QStringLiteral("Da controllare: %1 fatture in entrata, %2 ricevute col palmare "
                                                                   "da approvare%3").arg(fatture).arg(ricevute)
                                                        .arg(altri ? QStringLiteral(", %1 altri carichi").arg(altri) : QString())
                                                  : QString());
            if (totale)
                io->m_statoAccesso->setToolTip(io->schede()->tabToolTip(i));
        });
    });
}

void FinestraGestione::verificaAccesso()
{
    if (!client().configurato()) {
        abilita({}, QStringLiteral("Server non configurato: impostarlo nella scheda Impostazioni"));
        return;
    }
    if (!client().autenticato()) {
        abilita({}, QStringLiteral("Entrare con nome e PIN"));
        sondaServer();
        return;
    }
    QPointer<FinestraGestione> io(this);
    client().rpc(QStringLiteral("ruolo_corrente"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        io->m_nonRaggiungibile = !r.ok() && r.stato == 0;
        if (io->m_nonRaggiungibile && io->m_attesaServer > 0) {
            --io->m_attesaServer;
            io->abilita({}, QStringLiteral("Avvio del server del negozio in corso…"));
            QTimer::singleShot(3000, io, &FinestraGestione::verificaAccesso);
            return;
        }
        io->m_attesaServer = 0;
        if (!r.ok()) {
            QString testo = r.stato == 0 ? QStringLiteral("Server non raggiungibile: %1").arg(r.errore)
                                         : QStringLiteral("Accesso non riuscito: %1").arg(r.errore);
            if (r.stato == 0 && io->m_serverLocaleAssente && io->serverSuQuestoPc())
                testo = QStringLiteral("Server non raggiungibile: su questo PC il server del negozio non è installato "
                                       "(Installa.bat, rispondere S a \"Questo PC fa da server\")");
            io->abilita({}, testo);
            return;
        }
        const QString ruolo = scalare(r);
        if (ruolo.isEmpty()) {
            // Operatore disattivato: si torna all'accesso, dicendo perché
            io->client().esci();
            io->m_accesso->mostraErrore(QStringLiteral("Utente eliminato o disattivato"));
            return;
        }
        if (ruolo == QLatin1String("cassiere")) {
            io->client().esci();
            io->m_accesso->mostraErrore(QStringLiteral("Questo utente lavora solo in cassa: per la gestione serve un altro ruolo"));
            return;
        }
        const QString nome = ClientServer::nomeAccount(io->m_email);
        const bool appenaEntrato = io->m_ruolo.isEmpty();
        io->abilita(ruolo, QStringLiteral("Collegato come %1 (%2)").arg(nome, ruolo));
        if (appenaEntrato && ruolo != QLatin1String("magazziniere"))
            io->leggiAnni();
        if (!appenaEntrato || nome.isEmpty())
            return;
        // Il prossimo accesso è un tocco. L'amministratore vede tutti gli utenti: l'elenco si completa
        QStringList nomi = io->m_nomi;
        nomi.removeIf([&](const QString& n) {
            return n.compare(nome, Qt::CaseInsensitive) == 0 || n.compare(io->m_nomeScritto, Qt::CaseInsensitive) == 0;
        });
        io->ricordaNomi(nomi << nome);
        if (ruolo == QLatin1String("amministratore"))
            io->m_operatori->aggiorna();
    });
}

void FinestraGestione::ricordaNomi(QStringList nomi)
{
    nomi.sort(Qt::CaseInsensitive);
    m_nomi = nomi;
    QSettings(FinestraBase::fileImpostazioni(), QSettings::IniFormat).setValue(kNomi, m_nomi);
    m_accesso->impostaNomi(m_nomi, ClientServer::nomeAccount(m_email));
}

void FinestraGestione::impostaAnno(int anno)
{
    if (anno == m_oggi.year())
        anno = 0;
    if (anno == m_anno)
        return;
    m_anno = anno;
    const QList<QWidget*> consultazione{m_report, m_fatture, m_chiusure, vistaImpostazioni()};
    for (int i = 0; i < schede()->count(); ++i)
        schede()->setTabVisible(i, !anno || consultazione.contains(schede()->widget(i)));
    for (auto* v : std::as_const(m_vistaServer))
        v->impostaAnno(anno);
    m_avvisoAnno->setVisible(anno > 0);
    m_testoAnno->setText(QStringLiteral("Stai guardando il %1 — solo da consultare").arg(anno));
    m_tornaAnno->setText(QStringLiteral("Torna al %1").arg(m_oggi.year()));
    mostraAnni();
    if (m_ruolo.isEmpty())
        return;
    // Da un anno passato si apre Vendite; tornando all'anno in corso si resta dove si è
    if (anno && !consultazione.contains(schede()->currentWidget()))
        schede()->setCurrentWidget(m_report);
    else
        schedaAttivata(schede()->currentWidget());
}

void FinestraGestione::mostraAnni()
{
    const int oggi = m_oggi.year();
    QList<int> anni{oggi};
    for (int a = oggi - 1; m_primoAnno > 0 && a >= m_primoAnno; --a)
        anni << a;
    m_accesso->impostaAnni(anni);
    m_tastoAnno->setText(QStringLiteral("Anno %1").arg(m_anno ? m_anno : oggi));
    auto* menu = m_tastoAnno->menu();
    menu->clear();
    for (const int a : std::as_const(anni)) {
        auto* voce = menu->addAction(a == oggi ? QStringLiteral("%1 (in corso)").arg(a) : QString::number(a),
                                     this, [this, a] { impostaAnno(a); });
        voce->setCheckable(true);
        voce->setChecked(a == (m_anno ? m_anno : oggi));
    }
}

void FinestraGestione::leggiAnni()
{
    // Ognuna delle due può mancare (server non aggiornato, archivio vuoto): vale l'altra.
    const auto visto = [io = QPointer<FinestraGestione>(this)](const RispostaServer& r, const QString& campo) {
        if (!io || !r.ok())
            return;
        const int anno = r.json().array().first().toObject().value(campo).toString().left(4).toInt();
        if (anno < 2000 || anno > io->m_oggi.year() || (io->m_primoAnno > 0 && anno >= io->m_primoAnno))
            return;
        io->m_primoAnno = anno;
        QSettings(io->FinestraBase::fileImpostazioni(), QSettings::IniFormat).setValue(kPrimoAnno, anno);
        io->mostraAnni();
        io->m_tastoAnno->setVisible(!io->m_ruolo.isEmpty() && anno < io->m_oggi.year());
    };
    client().leggi(QStringLiteral("vendite?select=data_ora&order=data_ora.asc&limit=1"),
                   [visto](const RispostaServer& r) { visto(r, QStringLiteral("data_ora")); });
    client().leggi(QStringLiteral("v_fatture_storiche?select=data&order=data.asc&limit=1"),
                   [visto](const RispostaServer& r) { visto(r, QStringLiteral("data")); });
}

void FinestraGestione::apriTrovato(const QString& tipo, const QJsonObject& riga)
{
    const auto vai = [this](QWidget* scheda) {
        if (schede()->currentWidget() == scheda)
            schedaAttivata(scheda);
        else
            schede()->setCurrentWidget(scheda);   // la rilegge
    };
    if (tipo == QLatin1String("scontrino")) {
        m_report->mostraScontrino(riga);
        return;
    }
    if (tipo == QLatin1String("fattura")) {
        const QString id = riga.value("id").toString();
        if (riga.value("storica").toBool()) {
            m_fatture->apriArchivio(riga.value("numero").toString(), id);
            return;
        }
        impostaAnno(riga.value("data").toString().left(4).toInt());
        m_fatture->trova(id);
        vai(m_fatture);
        return;
    }
    if (tipo == QLatin1String("giorno")) {
        const QDate g = QDate::fromString(riga.value("giorno").toString(), Qt::ISODate);
        impostaAnno(g.year());
        schede()->setCurrentWidget(m_report);
        m_report->mostraScontrini(g);
        return;
    }
    impostaAnno(0);   // articoli e anagrafiche sono quelli di oggi
    const auto primo = [&riga](std::initializer_list<const char*> campi) {
        for (const auto* c : campi)
            if (const QString v = riga.value(QLatin1String(c)).toString(); !v.isEmpty())
                return v;
        return QString();
    };
    const QString id = riga.value("id").toString();
    if (tipo == QLatin1String("articolo")) {
        const QString codice = riga.value("codice").toString();
        m_articoliServer->trova(codice, QStringLiteral("codice"), codice);
        vai(m_paginaArticoli);
    } else if (tipo == QLatin1String("cliente")) {
        m_clienti->trova(primo({"partita_iva", "codice_fiscale", "ragione_sociale", "cognome"}), QStringLiteral("id"), id);
        vai(m_clienti);
    } else if (tipo == QLatin1String("fornitore")) {
        m_fornitori->trova(primo({"partita_iva", "ragione_sociale"}), QStringLiteral("id"), id);
        vai(m_fornitori);
    }
}

void FinestraGestione::giornoNuovo(const QDate& oggi)
{
    if (oggi == m_oggi)
        return;
    const QDate prima = m_oggi;
    m_oggi = oggi;
    mostraAnni();
    m_tornaAnno->setText(QStringLiteral("Torna al %1").arg(oggi.year()));
    for (auto* v : std::as_const(m_vistaServer))
        v->giornoNuovo(prima, oggi);
    if (m_ruolo.isEmpty())
        return;
    m_tastoAnno->setVisible(m_ruolo != QLatin1String("magazziniere") && m_primoAnno > 0 && m_primoAnno < oggi.year());
    if (schede()->currentWidget() == m_cruscotto || schede()->currentWidget() == m_report)
        schedaAttivata(schede()->currentWidget());
}

void FinestraGestione::mostraAccesso()
{
    if (!client().configurato() || !m_ruolo.isEmpty())
        return;
    m_soloImpostazioni = false;
    m_pila->setCurrentWidget(m_accesso);
    m_accesso->prepara();
    sondaServer();
}

void FinestraGestione::sondaServer()
{
    if (m_sondaInCorso || !client().configurato() || client().autenticato())
        return;
    m_riprovaSonda->stop();
    m_sondaInCorso = true;
    m_sonda->chiedi(QUrl(vistaImpostazioni()->impostazioni().server));
}

void FinestraGestione::serverSondato(bool risponde)
{
    m_sondaInCorso = false;
    if (client().autenticato())
        return;   // intanto si è entrati: ci pensa verificaAccesso
    m_nonRaggiungibile = !risponde;
    if (risponde) {
        m_attesaServer = 0;
        m_accesso->mostraServer(PaginaAccesso::Server::Risponde);
        return;
    }
    if (m_attesaServer > 0) {
        --m_attesaServer;
        m_accesso->mostraServer(PaginaAccesso::Server::InAvvio);
        m_riprovaSonda->start(3000);
        return;
    }
    m_accesso->mostraServer(PaginaAccesso::Server::Assente,
                            m_serverLocaleAssente && serverSuQuestoPc()
                                ? QStringLiteral("Su questo PC il server del negozio non è installato: rilanciare il programma di "
                                                 "installazione e scegliere «UFFICIO con il SERVER»")
                                : QString());
    m_riprovaSonda->start(10000);   // quando torna, il messaggio sparisce da solo
    ritrovaServer();                // il PC del server può aver cambiato indirizzo
}

void FinestraGestione::serverLocaleAssente()
{
    m_serverLocaleAssente = true;
    if (m_nonRaggiungibile)
        verificaAccesso();   // la prima verifica è già tornata: si rifà il messaggio
}

bool FinestraGestione::serverSuQuestoPc() const
{
    const QString host = QUrl(vistaImpostazioni()->impostazioni().server).host();
    if (host == QLatin1String("localhost") || host.startsWith(QLatin1String("127.")))
        return true;
    const QHostAddress indirizzo(host);
    const auto miei = QNetworkInterface::allAddresses();
    return !indirizzo.isNull() && miei.contains(indirizzo);
}

void FinestraGestione::attendiServer()
{
    const bool inAttesa = m_attesaServer > 0;
    m_attesaServer = 40;
    // La prima verifica è già tornata con "non raggiungibile": si ricomincia da qui. Se è ancora
    // in corso (o è già in attesa) ci pensa la sua risposta.
    if (m_nonRaggiungibile && !inAttesa)
        verificaAccesso();
}

void FinestraGestione::abilita(const QString& ruolo, const QString& messaggio)
{
    m_ruolo = ruolo;
    const bool tutto = ruolo == QLatin1String("amministratore") || ruolo == QLatin1String("responsabile");
    const bool magazzino = tutto || ruolo == QLatin1String("magazziniere");
    for (auto* v : std::as_const(m_vistaServer)) {
        const bool attiva = v == m_magazzino || v == m_ordini ? magazzino
                          : v == m_operatori ? ruolo == QLatin1String("amministratore")
                                             : tutto;
        const int i = schede()->indexOf(v);
        schede()->setTabEnabled(i, attiva);
        schede()->setTabToolTip(i, attiva ? QString() : messaggio);
    }
    // Articoli: con un server si lavora sul server (anche il magazziniere li consulta).
    const bool conServer = client().configurato();
    m_paginaArticoli->setCurrentWidget(conServer ? static_cast<QWidget*>(m_articoliServer) : m_articoli);
    const int iArticoli = schede()->indexOf(m_paginaArticoli);
    schede()->setTabEnabled(iArticoli, !conServer || magazzino);
    schede()->setTabToolTip(iArticoli, !conServer || magazzino ? QString() : messaggio);
    m_statoAccesso->setText(messaggio);
    m_statoAccesso->setStyleSheet(tutto || magazzino ? QString() : QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));

    // Accesso o schede. Con un ruolo si entra; senza, si torna all'accesso solo se la sessione non
    // c'è più: un momento senza rete non deve togliere il lavoro da davanti.
    const bool dentro = !ruolo.isEmpty();
    m_esci->setVisible(dentro);
    m_cerca->setVisible(magazzino);
    if (!dentro)
        m_cerca->pulisci();
    if (!dentro && !client().autenticato())
        impostaAnno(0);   // si riparte sempre dall'anno in corso
    m_tastoAnno->setVisible(tutto && m_primoAnno > 0 && m_primoAnno < m_oggi.year());
    if (dentro)
        m_soloImpostazioni = false;
    schede()->tabBar()->setVisible(!conServer || dentro || !m_soloImpostazioni);
    const bool eraAccesso = m_pila->currentWidget() == m_accesso;
    const bool accesso = conServer && !dentro && !m_soloImpostazioni && (eraAccesso || !client().autenticato());
    if (accesso && !eraAccesso) {
        m_accesso->prepara();
        m_pila->setCurrentWidget(m_accesso);
    } else if (accesso && client().autenticato()) {
        m_accesso->mostraErrore(messaggio);   // PIN giusto, ma il server poi non ha risposto
    } else if (!accesso && eraAccesso) {
        m_pila->setCurrentWidget(m_dentro);
        impostaAnno(tutto ? m_accesso->anno() : 0);   // il magazziniere lavora solo sull'anno in corso
        m_accesso->prepara();   // il PIN non resta scritto
        m_accesso->scegliAnno(0);   // la prossima volta si riparte dall'anno in corso
        for (int i = 0; dentro && i < schede()->count(); ++i)
            if (schede()->isTabEnabled(i) && schede()->isTabVisible(i)) {
                schede()->setCurrentIndex(i);   // la prima scheda che può usare
                break;
            }
    }

    // Scheda corrente disattivata: si passa alle Impostazioni.
    if (!schede()->isTabEnabled(schede()->currentIndex()))
        schede()->setCurrentIndex(schede()->count() - 1);
    else
        schedaAttivata(schede()->currentWidget());
    emit accessoVerificato(ruolo);
    aggiornaAvvisi();
}

void FinestraGestione::impostazioniApplicate(const Impostazioni& imp)
{
    m_palmare->impostazioni(imp);
    // Con un server gli articoli arrivano dalla sincronizzazione: qui si consultano soltanto.
    m_articoli->impostaSoloLettura(sync().configurato());
    QTimer::singleShot(0, this, &FinestraGestione::verificaAccesso);
}

void FinestraGestione::sincronizzazioneTerminata(bool, int, int articoli)
{
    if (articoli > 0)
        m_articoli->aggiorna();
}

void FinestraGestione::schedaAttivata(QWidget* scheda)
{
    if (scheda == m_palmare) {
        m_palmare->aggiorna();   // la rete può essere cambiata
    } else if (scheda == m_paginaArticoli) {
        if (m_paginaArticoli->currentWidget() == m_articoli)
            m_articoli->aggiorna();
        else if (!m_ruolo.isEmpty())
            m_articoliServer->aggiorna();
    } else if (auto* v = qobject_cast<VistaServer*>(scheda)) {
        if (!m_ruolo.isEmpty())
            v->aggiorna();
    }
}

} // namespace mdr
