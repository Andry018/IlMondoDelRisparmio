#include "finestrabase.h"

#include "installazioneaggiornamento.h"
#include "locale/aggiornatore.h"
#include "locale/sincronizzatore.h"
#include "vistaimpostazioni.h"

#include <QApplication>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>

#include "stile.h"
#include <QTime>
#include <QTimer>
#include <QUrl>

namespace mdr {

namespace {
constexpr int intervalloSyncMs = 60 * 1000;
constexpr int ritardoSyncPrestoMs = 2000;
constexpr int primoControlloAggiornamentiMs = 60 * 1000;
constexpr int intervalloAggiornamentiMs = 4 * 60 * 60 * 1000;
// Ricerca del server in rete quando non risponde (es. il PC del server ha cambiato indirizzo):
// la prima subito, poi al massimo ogni 2 minuti finché resta irraggiungibile.
constexpr qint64 intervalloRicercaMs = 2 * 60 * 1000;
} // namespace

FinestraBase::FinestraBase(Postazione postazione, ArchivioLocale& archivio, Impostazioni impostazioni,
                           QString fileImpostazioni, QString infoPostazione, QWidget* parent)
    : QMainWindow(parent)
    , m_archivio(archivio)
    , m_ricordaSessione(postazione == Postazione::Cassa)
    , m_impIniziali(impostazioni)
    , m_fileImpostazioni(std::move(fileImpostazioni))
    , m_sync(new Sincronizzatore(archivio, nullptr, this))
{
    resize(1200, 760);
    if (!m_ricordaSessione) {
        impostazioni.refreshToken.clear();
        m_impIniziali.refreshToken.clear();
    }

    m_sync->configura(QUrl(impostazioni.server), impostazioni.apiKey);
    m_sync->impostaRefreshToken(impostazioni.refreshToken);
    // Gli aggiornamenti si scaricano nella cartella dati del programma (accanto al file .ini).
    m_aggiornatore = new Aggiornatore(QCoreApplication::applicationVersion(),
                                      QFileInfo(m_fileImpostazioni).absolutePath(), this);
    m_aggiornatore->configura(impostazioni.repositoryAggiornamenti, impostazioni.tokenAggiornamenti);

    // Gestione: menu laterale con icone (le schede sono tante); cassa: linguette in alto, che
    // lasciano tutta la larghezza dello schermo del POS alla vendita.
    if (postazione == Postazione::Gestione)
        m_schede = new SchedeLaterali(this);
    else {
        m_schede = new QTabWidget(this);
        // Da lontano e col dito: linguette più grandi di quelle normali
        m_schede->tabBar()->setStyleSheet(QStringLiteral("QTabBar { font-size: 13pt; } QTabBar::tab { padding: 8px 18px; }"));
        m_schede->setIconSize(QSize(22, 22));
    }
    m_schede->setFocusPolicy(Qt::NoFocus);
    setCentralWidget(m_schede);
    m_impostazioni = new VistaImpostazioni(postazione, std::move(impostazioni), archivio, *m_sync,
                                           *m_aggiornatore, std::move(infoPostazione), m_schede);

    m_statoServer = new QLabel(this);
    statusBar()->addWidget(m_statoServer, 1);
    // Aggiornamento pronto: si tocca qui, senza cercarlo nelle Impostazioni
    m_statoAggiornamento = new QPushButton(this);
    m_statoAggiornamento->setObjectName("aggiornamento_pronto");
    m_statoAggiornamento->setFocusPolicy(Qt::NoFocus);
    m_statoAggiornamento->setStyleSheet(QStringLiteral(
        "QPushButton { background: #1e88e5; color: white; font-weight: bold; border: none; border-radius: 6px; padding: 6px 14px; }"
        "QPushButton:pressed { background: #1565c0; }"));
    m_statoAggiornamento->hide();
    connect(m_statoAggiornamento, &QPushButton::clicked, this, [this] { installaAggiornamento(); });
    statusBar()->addPermanentWidget(m_statoAggiornamento);

    m_periodico = new QTimer(this);
    m_periodico->setInterval(intervalloSyncMs);
    m_presto = new QTimer(this);
    m_presto->setSingleShot(true);
    m_presto->setInterval(ritardoSyncPrestoMs);
    connect(m_periodico, &QTimer::timeout, m_sync, &Sincronizzatore::sincronizza);
    connect(m_presto, &QTimer::timeout, m_sync, &Sincronizzatore::sincronizza);
}

ClientServer& FinestraBase::client() const
{
    return m_sync->client();
}

void FinestraBase::aggiungiScheda(QWidget* vista, const QString& titolo, const QString& icona, const QString& gruppo)
{
    const int i = m_schede->addTab(vista, titolo);
    if (auto* laterali = qobject_cast<SchedeLaterali*>(m_schede)) {
        laterali->impostaGruppo(i, gruppo);
        laterali->impostaIcona(i, icona);
    } else if (!icona.isEmpty()) {
        m_iconeSchede.insert(i, icona);
        m_schede->setTabIcon(i, iconaMenu(icona, coloriAttuali().testoSecondario, 32));
    }
}

void FinestraBase::changeEvent(QEvent* e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange)
        for (auto it = m_iconeSchede.cbegin(); it != m_iconeSchede.cend(); ++it)
            m_schede->setTabIcon(it.key(), iconaMenu(it.value(), coloriAttuali().testoSecondario, 32));
}

void FinestraBase::completa()
{
    aggiungiScheda(m_impostazioni, QStringLiteral("Impostazioni"), QStringLiteral("impostazioni"), QStringLiteral("Negozio e programma"));
    for (int i = 0; i < m_schede->count(); ++i) {
        auto* s = new QShortcut(QKeySequence(Qt::ALT | Qt::Key(Qt::Key_1 + i)), this);
        connect(s, &QShortcut::activated, this, [this, i] {
            if (m_schede->isTabVisible(i))
                m_schede->setCurrentIndex(i);
        });
        m_schede->setTabToolTip(i, QStringLiteral("Alt+%1").arg(i + 1));
    }

    connect(m_schede, &QTabWidget::currentChanged, this, [this](int indice) {
        QWidget* scheda = m_schede->widget(indice);
        if (scheda == m_impostazioni)
            m_impostazioni->aggiorna();
        else
            schedaAttivata(scheda);
    });
    connect(m_impostazioni, &VistaImpostazioni::impostazioniCambiate, this, &FinestraBase::applica);
    connect(m_impostazioni, &VistaImpostazioni::temaScelto, this, [this](TemaStile tema) {
        salvaTema(m_fileImpostazioni, tema);
        applicaStile(tema);
    });
    connect(m_sync, &Sincronizzatore::messaggio, m_impostazioni, &VistaImpostazioni::log);
    connect(m_sync, &Sincronizzatore::terminata, this, [this](bool ok, int inviate, int articoli) {
        m_impostazioni->log(QStringLiteral("Sincronizzazione %1: %2 operazioni inviate, %3 articoli aggiornati")
                                .arg(ok ? QStringLiteral("completata") : QStringLiteral("non riuscita"))
                                .arg(inviate).arg(articoli));
        m_statoServer->setText(ok ? QStringLiteral("Server: sincronizzato alle %1")
                                        .arg(QTime::currentTime().toString(QStringLiteral("HH:mm")))
                                  : QStringLiteral("Server: non raggiungibile, si lavora in locale"));
        m_statoServer->setStyleSheet(ok ? QString() : QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));
        aggiornaStato();
        sincronizzazioneTerminata(ok, inviate, articoli);
        if (!ok)
            ritrovaServer();
    });
    // Anche un accesso non riuscito può essere un server che ha cambiato indirizzo.
    connect(m_sync, &Sincronizzatore::accessoFallito, this, &FinestraBase::ritrovaServer);
    m_ricerca = new RicercaServer(this);
    connect(m_ricerca, &RicercaServer::finita, this, &FinestraBase::ricercaFinita);

    // Aggiornamenti: uno già scaricato si ritrova subito; poi controllo periodico su GitHub.
    m_controlloAggiornamenti = new QTimer(this);
    m_controlloAggiornamenti->setInterval(intervalloAggiornamentiMs);
    connect(m_controlloAggiornamenti, &QTimer::timeout, m_aggiornatore, &Aggiornatore::controlla);
    m_controlloAggiornamenti->start();
    QTimer::singleShot(primoControlloAggiornamentiMs, m_aggiornatore, [this] {
        if (m_aggiornatore->configurato())
            m_aggiornatore->controlla();
    });
    connect(m_aggiornatore, &Aggiornatore::statoCambiato, this, [this] {
        const bool pronto = m_aggiornatore->stato() == Aggiornatore::Stato::Pronto;
        if (pronto)
            m_statoAggiornamento->setText((pcDelServer() ? QStringLiteral("Aggiorna tutto alla versione %1")
                                                         : QStringLiteral("Aggiorna alla versione %1"))
                                              .arg(m_aggiornatore->versionePronta()));
        m_statoAggiornamento->setVisible(pronto);
    });
    connect(m_impostazioni, &VistaImpostazioni::installazioneRichiesta, this, [this] { installaAggiornamento(); });
    // aggiorna.ps1 scrive l'esito dopo che il programma nuovo ha confermato l'avvio: si guarda più volte
    for (const int dopo : {500, 6000, 12000, 25000})
        QTimer::singleShot(dopo, this, &FinestraBase::mostraEsitoAggiornamento);
    m_aggiornatore->cercaPronto();

    applica(m_impIniziali);
    m_periodico->start();
    QTimer::singleShot(0, m_sync, &Sincronizzatore::sincronizza);
}

void FinestraBase::applica(const Impostazioni& imp)
{
    Impostazioni daSalvare = imp;
    if (!m_ricordaSessione)
        daSalvare.refreshToken.clear();
    daSalvare.salva(m_fileImpostazioni);
    m_sync->configura(QUrl(imp.server), imp.apiKey);
    if (imp.refreshToken != m_sync->refreshToken())
        m_sync->impostaRefreshToken(imp.refreshToken);

    if (!m_sync->configurato())
        m_statoServer->setText(QStringLiteral("Server non configurato: solo locale"));
    else if (!m_sync->autenticato())
        m_statoServer->setText(m_ricordaSessione ? QStringLiteral("Server: accesso richiesto (scheda Impostazioni)")
                                                : QStringLiteral("Server: accesso richiesto"));
    else if (!m_statoServer->text().startsWith(QStringLiteral("Server: sincronizzato")))
        // Appena collegati: fino alla fine della prima sincronizzazione (lunga con migliaia di
        // articoli) resterebbe scritto "accesso richiesto".
        m_statoServer->setText(QStringLiteral("Server: collegato, sincronizzazione in corso…"));
    m_statoServer->setStyleSheet(QString());
    m_aggiornatore->configura(imp.repositoryAggiornamenti, imp.tokenAggiornamenti);
    impostazioniApplicate(imp);
    aggiornaStato();
}

void FinestraBase::aggiornaStato()
{
    m_impostazioni->aggiorna();
}

void FinestraBase::mostraEsitoAggiornamento()
{
    bool riuscito = false;
    const QString testo = esitoAggiornamento(QFileInfo(m_fileImpostazioni).absolutePath(), &riuscito);
    if (testo.isEmpty())
        return;
    m_impostazioni->log(testo);
    auto* avviso = new QMessageBox(riuscito ? QMessageBox::Information : QMessageBox::Warning,
                                   riuscito ? QStringLiteral("Aggiornamento completato") : QStringLiteral("Aggiornamento non riuscito"),
                                   testo, QMessageBox::Ok, this);
    avviso->setAttribute(Qt::WA_DeleteOnClose);
    avviso->open();   // senza fermare il programma, che sta partendo
}

bool FinestraBase::confermaInstallazione()
{
    const QString versione = m_aggiornatore->versionePronta();
    const QString testo = pcDelServer()
        ? QStringLiteral("Aggiornare tutto alla versione %1?\n\n"
                         "Prima si fa una copia dei dati, poi si aggiornano il server e i programmi. "
                         "Ci vuole qualche minuto e il programma si riapre da solo.\n"
                         "Se Windows chiede il permesso, toccare Sì.\n\n"
                         "Le casse intanto possono vendere.").arg(versione)
        : QStringLiteral("È disponibile la versione %1.\n"
                         "Installarla adesso? Il programma si riavvia (circa un minuto).").arg(versione);
    return QMessageBox::question(this, QStringLiteral("Aggiornamento"), testo) == QMessageBox::Yes;
}

void FinestraBase::proponiAggiornamento()
{
    if (m_aggiornatore->stato() != Aggiornatore::Stato::Pronto
        || !serverPronto(m_aggiornatore->versionePronta(), QUrl(m_impostazioni->impostazioni().server)))
        return;
    if (confermaInstallazione())
        installaAggiornamento(true);
}

void FinestraBase::installaAggiornamento(bool giaChiesto)
{
    if (m_aggiornatore->stato() != Aggiornatore::Stato::Pronto)
        return;
    QString motivo;
    if (!puoInstallareAggiornamento(&motivo)) {
        QMessageBox::information(this, QStringLiteral("Aggiornamento"), motivo);
        return;
    }
    // Il pacchetto contiene cassa e gestione: tutte e due devono essere chiuse.
    QString altro;
    if (altroProgrammaAperto(&altro)) {
        QMessageBox::information(this, QStringLiteral("Aggiornamento"),
                                 QStringLiteral("Chiudere prima %1 su questo PC, poi riprovare.").arg(altro));
        return;
    }
    if (!serverPronto(m_aggiornatore->versionePronta(), QUrl(m_impostazioni->impostazioni().server), &motivo)) {
        QMessageBox::information(this, QStringLiteral("Aggiornamento"), motivo);
        return;
    }
    if (!giaChiesto && !confermaInstallazione())
        return;
    QString errore;
    if (!avviaInstallazioneAggiornamento(m_aggiornatore->zipPronto(), m_aggiornatore->versionePronta(),
                                         QFileInfo(m_fileImpostazioni).absolutePath(), &errore)) {
        QMessageBox::warning(this, QStringLiteral("Aggiornamento"), errore);
        return;
    }
    // aggiorna.ps1 aspetta che il programma sia chiuso, installa e lo riavvia.
    QApplication::quit();
}

void FinestraBase::ritrovaServer()
{
    const Impostazioni& imp = m_impostazioni->impostazioni();
    const QUrl attuale(imp.server);
    if (!m_sync->configurato() || !attuale.isValid() || m_ricerca->inCorso())
        return;
    if (m_ultimaRicerca.isValid() && m_ultimaRicerca.elapsed() < intervalloRicercaMs)
        return;
    m_ultimaRicerca.start();
    m_ricerca->cerca(quint16(attuale.port(RicercaServer::portaPredefinita)));
}

void FinestraBase::ricercaFinita(const QList<ServerTrovato>& trovati)
{
    const Impostazioni& imp = m_impostazioni->impostazioni();
    const QUrl attuale(imp.server);
    for (const auto& t : trovati) {
        // Stessa chiave = stesso server del negozio: un altro server (altra chiave) non si prende mai.
        if (t.chiave != imp.apiKey)
            continue;
        const QUrl trovato(t.indirizzo);
        if (trovato.host() == attuale.host() && trovato.port(80) == attuale.port(80))
            return;   // risponde all'indirizzo di sempre: il problema era altrove
        m_impostazioni->serverRitrovato(t.indirizzo);
        m_statoServer->setText(QStringLiteral("Server ritrovato a %1, sincronizzazione…").arg(trovato.host()));
        m_statoServer->setStyleSheet(QString());
        m_ultimaRicerca.invalidate();
        sincronizzaPresto();
        return;
    }
}

void FinestraBase::sincronizzaPresto()
{
    if (m_sync->configurato() && m_sync->autenticato())
        m_presto->start();
}

} // namespace mdr
