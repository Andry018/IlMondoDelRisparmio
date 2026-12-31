#include "vistaimpostazioni.h"

#include "collegamentocassa.h"
#include "comune.h"
#include "fiscal/customxml.h"
#include "installazioneaggiornamento.h"
#include "locale/aggiornatore.h"
#include "locale/archiviolocale.h"
#include "locale/clientserver.h"
#include "locale/ricercaserver.h"
#include "locale/sincronizzatore.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QFrame>
#include <QFormLayout>
#include <QGuiApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTime>
#include <QUrl>
#include <QVBoxLayout>

namespace mdr {

VistaImpostazioni::VistaImpostazioni(Postazione postazione, Impostazioni impostazioni, ArchivioLocale& archivio,
                                     Sincronizzatore& sync, Aggiornatore& aggiornatore, QString infoPostazione,
                                     QWidget* parent)
    : QWidget(parent)
    , m_postazione(postazione)
    , m_imp(std::move(impostazioni))
    , m_archivio(archivio)
    , m_sync(sync)
    , m_aggiornatore(aggiornatore)
    , m_infoPostazione(std::move(infoPostazione))
{
    if (m_postazione == Postazione::Cassa)
        preparaCassa();
    else
        preparaGestione();

    connect(&m_aggiornatore, &Aggiornatore::statoCambiato, this, &VistaImpostazioni::aggiornaStatoAggiornamenti);
    connect(&m_aggiornatore, &Aggiornatore::messaggio, this, &VistaImpostazioni::log);
    aggiornaStatoAggiornamenti();
    connect(&m_sync, &Sincronizzatore::terminata, this, [this](bool ok, int inviate, int articoli) {
        if (!m_syncChiesta)
            return;   // quella di ogni minuto non si annuncia
        m_syncChiesta = false;
        mostraEsito(ok ? QStringLiteral("Fatto: %1 operazioni inviate, %2 articoli aggiornati.").arg(inviate).arg(articoli)
                       : QStringLiteral("Il server non risponde: la cassa continua a vendere e riprova da sola."), ok);
        aggiorna();
    });
    connect(&m_sync, &Sincronizzatore::accessoRiuscito, this, [this](const QString& email) {
        m_imp.email = email;
        log(QStringLiteral("Accesso eseguito come %1").arg(ClientServer::nomeAccount(email)));
        emit impostazioniCambiate(m_imp);
        aggiorna();
        m_sync.sincronizza();
    });
    connect(&m_sync, &Sincronizzatore::accessoFallito, this, [this](const QString& errore) {
        log(QStringLiteral("Accesso non riuscito: %1").arg(errore));
        aggiorna();
    });
    connect(&m_sync, &Sincronizzatore::refreshTokenCambiato, this, [this](const QString& token) {
        m_imp.refreshToken = token;
        emit impostazioniCambiate(m_imp);
        aggiorna();
    });
    // Valori più lunghi del campo (es. Pagamenti RT): si vede l'inizio, non la fine.
    for (auto* campo : findChildren<QLineEdit*>())
        campo->setCursorPosition(0);
    aggiorna();
}

QWidget* VistaImpostazioni::creaGruppoServer(QWidget* parent)
{
    const bool cassa = m_postazione == Postazione::Cassa;
    auto* gruppoServer = new QGroupBox(cassa ? QStringLiteral("Server del negozio") : QStringLiteral("Postazione e server"), parent);
    auto* formServer = new QFormLayout(gruppoServer);
    m_server = new QLineEdit(m_imp.server, gruppoServer);
    m_server->setObjectName("impostazioni_server");
    m_server->setPlaceholderText(QStringLiteral("es. 192.168.1.10 — vuoto = solo locale"));
    m_apiKey = new QLineEdit(m_imp.apiKey, gruppoServer);
    m_apiKey->setObjectName("impostazioni_chiave");
    m_apiKey->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_apiKey->setPlaceholderText(QStringLiteral("vuota = la chiede al server salvando"));
    auto* cerca = new QPushButton(QStringLiteral("Cerca il server"), gruppoServer);
    cerca->setObjectName("impostazioni_cerca_server");
    cerca->setToolTip(QStringLiteral("Cerca il server del negozio in questo PC e nella sua rete locale"));
    m_statoServer = new QLabel(gruppoServer);
    m_statoServer->setObjectName("impostazioni_stato_server");
    m_statoServer->setWordWrap(true);
    m_statoServer->hide();
    m_ricerca = new RicercaServer(this);
    formServer->addRow(cassa ? QStringLiteral("Indirizzo") : QStringLiteral("Server"), m_server);
    formServer->addRow(cassa ? QStringLiteral("Chiave") : QStringLiteral("Chiave API"), m_apiKey);
    formServer->addRow(QString(), cerca);
    formServer->addRow(m_statoServer);
    connect(cerca, &QPushButton::clicked, this, &VistaImpostazioni::cercaServer);
    connect(m_ricerca, &RicercaServer::finita, this, [this](const QList<ServerTrovato>& trovati) {
        m_statoServer->show();
        if (trovati.isEmpty()) {
            m_statoServer->setText(QStringLiteral("Nessun server trovato. È acceso? Altrimenti scrivere il suo "
                                                  "indirizzo (es. 192.168.1.10) e premere Salva."));
            return;
        }
        QStringList altri;
        for (int i = 1; i < trovati.size(); ++i)
            altri << trovati[i].indirizzo;
        m_server->setText(trovati.first().indirizzo);
        m_apiKey->setText(trovati.first().chiave);
        m_statoServer->setText(altri.isEmpty()
                                   ? QStringLiteral("Trovato %1: premere Salva.").arg(trovati.first().indirizzo)
                                   : QStringLiteral("Trovato %1 (ci sono anche %2): premere Salva.")
                                         .arg(trovati.first().indirizzo, altri.join(QStringLiteral(", "))));
    });
    // Chiave chiesta al server scritto a mano (Salva con la chiave vuota): arrivata, si salva.
    connect(m_ricerca, &RicercaServer::presentazione, this,
            [this](const QUrl& indirizzo, const QString& chiave, const QString& errore) {
                if (RicercaServer::completaIndirizzo(m_server->text()) != indirizzo.toString(QUrl::StripTrailingSlash))
                    return;   // intanto l'indirizzo è cambiato
                m_statoServer->show();
                if (chiave.isEmpty()) {
                    m_statoServer->setText(QStringLiteral("Il server non ha dato la chiave (%1). È l'indirizzo giusto? "
                                                          "Altrimenti copiare anon_key da chiavi.txt del server.")
                                               .arg(errore));
                    return;
                }
                m_apiKey->setText(chiave);
                m_statoServer->setText(QStringLiteral("Chiave ricevuta dal server."));
                this->salva();
            });
    return gruppoServer;
}

void VistaImpostazioni::preparaGestione()
{
    // Due schede: Generale (postazione, server, aggiornamenti, sincronizzazione) e Registratore (reparti).
    auto* principale = new QVBoxLayout(this);
    principale->setContentsMargins(0, 0, 0, 0);
    auto* schede = new QTabWidget(this);
    schede->setObjectName("impostazioni_schede");
    principale->addWidget(schede);
    auto* generale = new QWidget(schede);
    auto* colonne = new QHBoxLayout(generale);
    schede->addTab(generale, QStringLiteral("Generale"));
    // La colonna sinistra scorre: con tutti i gruppi imporrebbe la sua altezza a tutta la finestra.
    auto* scorrimento = new QScrollArea(this);
    scorrimento->setObjectName("impostazioni_scorrimento");
    scorrimento->setWidgetResizable(true);
    scorrimento->setFrameShape(QFrame::NoFrame);
    scorrimento->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScroller::grabGesture(scorrimento->viewport(), QScroller::TouchGesture);
    auto* pannello = new QWidget(scorrimento);
    auto* sinistra = new QVBoxLayout(pannello);
    sinistra->setContentsMargins(0, 0, 0, 0);
    colonne->addWidget(scorrimento, 1);

    // Stile della gestione: si vede appena scelto
    auto* gruppoStile = new QGroupBox(QStringLiteral("Aspetto"), this);
    auto* formStile = new QFormLayout(gruppoStile);
    auto* tema = new QComboBox(gruppoStile);
    tema->setObjectName("impostazioni_tema");
    for (const auto t : tuttiITemi())
        tema->addItem(campioneTema(t), nomeTema(t), int(t));
    tema->setIconSize(QSize(28, 18));
    tema->setCurrentIndex(std::max(0, tema->findData(int(temaAttuale()))));
    connect(tema, &QComboBox::activated, this, [this, tema] { emit temaScelto(TemaStile(tema->currentData().toInt())); });
    formStile->addRow(QStringLiteral("Stile (colori)"), tema);
    sinistra->addWidget(gruppoStile);

    sinistra->addWidget(creaGruppoServer(this));
    auto* salva = new QPushButton(QStringLiteral("Salva"), this);
    salva->setObjectName("salva_impostazioni");
    auto* rigaSalva = new QHBoxLayout;
    rigaSalva->addStretch();
    rigaSalva->addWidget(salva);
    sinistra->addLayout(rigaSalva);

    // Accesso operatore.
    auto* gruppoAccesso = new QGroupBox(QStringLiteral("Accesso"), this);
    auto* formAccesso = new QFormLayout(gruppoAccesso);
    m_statoAccesso = new QLabel(gruppoAccesso);
    m_statoAccesso->setWordWrap(true);
    auto* bottoniAccesso = new QHBoxLayout;
    m_accedi = new QPushButton(QStringLiteral("Vai all'accesso"), gruppoAccesso);
    m_accedi->setObjectName("vai_accesso");
    m_esci = new QPushButton(QStringLiteral("Esci"), gruppoAccesso);
    bottoniAccesso->addWidget(m_accedi);
    bottoniAccesso->addWidget(m_esci);
    bottoniAccesso->addStretch();
    formAccesso->addRow(QString(), bottoniAccesso);
    formAccesso->addRow(m_statoAccesso);
    sinistra->addWidget(gruppoAccesso);

    // Informazioni sulla postazione.
    auto* gruppoInfo = new QGroupBox(QStringLiteral("Postazione"), this);
    auto* layoutInfo = new QVBoxLayout(gruppoInfo);
    m_info = new QLabel(gruppoInfo);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_info->setWordWrap(true);
    layoutInfo->addWidget(m_info);
    auto* bottoniFinestra = new QHBoxLayout;
    auto* riduci = new QPushButton(QStringLiteral("Riduci a icona"), gruppoInfo);
    auto* esci = new QPushButton(QStringLiteral("Esci dal programma"), gruppoInfo);
    esci->setObjectName("esci");
    for (auto* b : {riduci, esci}) {
        b->setMinimumHeight(48);
        bottoniFinestra->addWidget(b);
    }
    layoutInfo->addLayout(bottoniFinestra);
    connect(riduci, &QPushButton::clicked, this, [this] { window()->showMinimized(); });
    connect(esci, &QPushButton::clicked, this, [this] { window()->close(); });
    sinistra->addWidget(gruppoInfo);

    auto* gruppoAgg = new QGroupBox(QStringLiteral("Aggiornamenti (versione installata %1)")
                                        .arg(QCoreApplication::applicationVersion()), this);
    auto* formAgg = new QFormLayout(gruppoAgg);
    m_repository = new QLineEdit(m_imp.repositoryAggiornamenti, gruppoAgg);
    m_repository->setPlaceholderText(QStringLiteral("proprietario/repository su GitHub"));
    m_tokenAggiornamenti = new QLineEdit(m_imp.tokenAggiornamenti, gruppoAgg);
    m_tokenAggiornamenti->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_tokenAggiornamenti->setPlaceholderText(QStringLiteral("solo per repository privati (sola lettura)"));
    m_statoAggiornamenti = new QLabel(gruppoAgg);
    m_statoAggiornamenti->setWordWrap(true);
    auto* bottoniAgg = new QHBoxLayout;
    m_controlla = new QPushButton(QStringLiteral("Controlla ora"), gruppoAgg);
    m_installa = new QPushButton(pcDelServer() ? QStringLiteral("Aggiorna tutto") : QStringLiteral("Installa e riavvia"), gruppoAgg);
    m_installa->setObjectName("installa_aggiornamento");
    auto* salvaAgg = new QPushButton(QStringLiteral("Salva"), gruppoAgg);
    connect(salvaAgg, &QPushButton::clicked, this, &VistaImpostazioni::salva);
    bottoniAgg->addWidget(m_controlla);
    bottoniAgg->addWidget(m_installa);
    // Da dove si scaricano: di solito non si tocca, resta nascosto
    auto* avanzate = new QPushButton(QStringLiteral("Avanzate"), gruppoAgg);
    avanzate->setObjectName("aggiornamenti_avanzate");
    avanzate->setCheckable(true);
    bottoniAgg->addWidget(avanzate);
    formAgg->addRow(m_statoAggiornamenti);
    formAgg->addRow(bottoniAgg);
    formAgg->addRow(QStringLiteral("Repository"), m_repository);
    formAgg->addRow(QStringLiteral("Token"), m_tokenAggiornamenti);
    formAgg->addRow(salvaAgg);
    auto mostraAvanzate = [formAgg, salvaAgg, this](bool si) {
        formAgg->setRowVisible(m_repository, si);
        formAgg->setRowVisible(m_tokenAggiornamenti, si);
        formAgg->setRowVisible(salvaAgg, si);
    };
    connect(avanzate, &QPushButton::toggled, this, mostraAvanzate);
    mostraAvanzate(false);
    sinistra->addWidget(gruppoAgg);
    sinistra->addStretch();
    scorrimento->setWidget(pannello);
    // Larga quanto serve ai gruppi: si scorre solo in verticale.
    scorrimento->setMinimumWidth(pannello->minimumSizeHint().width()
                                 + scorrimento->verticalScrollBar()->sizeHint().width());

    connect(m_controlla, &QPushButton::clicked, this, [this] { m_aggiornatore.controlla(); });
    connect(m_installa, &QPushButton::clicked, this, &VistaImpostazioni::installazioneRichiesta);

    // Colonna destra: sincronizzazione e reparti.
    auto* destra = new QVBoxLayout;
    colonne->addLayout(destra, 1);
    auto* gruppoSync = new QGroupBox(QStringLiteral("Sincronizzazione"), this);
    auto* layoutSync = new QVBoxLayout(gruppoSync);
    m_sincronizza = new QPushButton(QStringLiteral("Sincronizza ora"), gruppoSync);
    m_log = new QPlainTextEdit(gruppoSync);
    m_log->setReadOnly(true);
    layoutSync->addWidget(m_sincronizza);
    auto* rimetti = new QPushButton(QStringLiteral("Rimetti in coda le operazioni rifiutate"), gruppoSync);
    rimetti->setObjectName("rimetti_in_coda");
    rimetti->setToolTip(QStringLiteral("Dopo aver corretto il problema sul server: le operazioni rifiutate "
                                       "vengono reinviate alla prossima sincronizzazione"));
    layoutSync->addWidget(rimetti);
    connect(rimetti, &QPushButton::clicked, this, &VistaImpostazioni::rimettiInCoda);
    layoutSync->addWidget(m_log, 1);
    destra->addWidget(gruppoSync, 2);

    schede->addTab(creaGruppoReparti(schede), QStringLiteral("Registratore"));

    connect(salva, &QPushButton::clicked, this, &VistaImpostazioni::salva);
    connect(m_accedi, &QPushButton::clicked, this, &VistaImpostazioni::accedi);
    connect(m_esci, &QPushButton::clicked, this, &VistaImpostazioni::esci);
    connect(m_sincronizza, &QPushButton::clicked, this, &VistaImpostazioni::sincronizzaOra);
}

// --- Cassa: si usa in piedi, col dito e da lontano. Una pagina di comandi con lo stato in chiaro, e
// le cose che si toccano una volta sola nelle altre pagine.

void VistaImpostazioni::preparaCassa()
{
    auto* tutto = new QVBoxLayout(this);
    tutto->setContentsMargins(6, 0, 6, 0);
    m_schede = new QTabWidget(this);
    m_schede->setObjectName("impostazioni_schede");
    ingrandisciLinguette(m_schede);
    tutto->addWidget(m_schede, 1);
    m_esito = new QLabel(this);
    m_esito->setObjectName("impostazioni_esito");
    m_esito->setFont(fontGrande(font(), 14, true));
    m_esito->setWordWrap(true);
    m_esito->setMinimumHeight(44);
    m_esito->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    tutto->addWidget(m_esito);

    // Prima le pagine coi campi: i comandi ne usano alcuni
    auto* comandi = creaPaginaComandi(m_schede);
    m_paginaServer = creaPaginaServer(m_schede);
    auto* registratore = creaPaginaRegistratore(m_schede);
    auto* pagamenti = creaPaginaPagamenti(m_schede);
    auto* assistenza = creaPaginaAssistenza(m_schede);
    connect(m_rtConnessione, &QComboBox::currentIndexChanged, this, &VistaImpostazioni::aggiornaCampiRt);
    aggiornaCampiRt();
    const QList<QPair<QWidget*, QString>> pagine{{comandi, QStringLiteral("Comandi")},
                                                 {m_paginaServer, QStringLiteral("Server")},
                                                 {registratore, QStringLiteral("Registratore")},
                                                 {pagamenti, QStringLiteral("Pagamenti e IVA")},
                                                 {assistenza, QStringLiteral("Assistenza")}};
    for (const auto& [pagina, titolo] : pagine) {
        m_schede->addTab(pagina, titolo);
        if (pagina == comandi)
            continue;
        ingrandisciPagina(pagina);
    }
}

QWidget* VistaImpostazioni::creaPaginaComandi(QWidget* parent)
{
    auto* pagina = new QWidget(parent);
    auto* tutto = new QVBoxLayout(pagina);
    tutto->setSpacing(12);

    // Come sta la cassa, in tre riquadri
    auto* stato = new QHBoxLayout;
    stato->setSpacing(12);
    auto riquadro = [&](const QString& titolo, const QString& nome, QPushButton* tasto) {
        auto* cornice = new QGroupBox(pagina);
        auto* l = new QVBoxLayout(cornice);
        l->setSpacing(4);
        auto* t = new QLabel(titolo, cornice);
        t->setFont(fontGrande(font(), 12));
        t->setProperty("ruolo", QStringLiteral("nota"));
        Riquadro r;
        r.stato = new QLabel(cornice);
        r.stato->setObjectName(nome);
        r.stato->setFont(fontGrande(font(), 18, true));
        r.stato->setWordWrap(true);
        r.dettaglio = new QLabel(cornice);
        r.dettaglio->setFont(fontGrande(font(), 12));
        r.dettaglio->setWordWrap(true);
        l->addWidget(t);
        l->addWidget(r.stato);
        l->addWidget(r.dettaglio);
        l->addStretch();
        if (tasto) {
            tasto->setParent(cornice);
            l->addWidget(tasto);
        }
        stato->addWidget(cornice, 1);
        return r;
    };
    // I due tasti compaiono solo quando servono
    m_accedi = tastoGrande(QStringLiteral("Collega la cassa"), QStringLiteral("vai_accesso"), 52, kBlu, pagina, 14);
    m_tastoRifiutate = tastoGrande(QStringLiteral("Riprova a inviarle"), QStringLiteral("rimetti_in_coda"), 52, kArancio, pagina, 14);
    m_tastoRifiutate->setToolTip(QStringLiteral("Dopo aver corretto il problema sul server: le operazioni rifiutate "
                                                "vengono reinviate"));
    m_riquadroServer = riquadro(QStringLiteral("Server"), QStringLiteral("stato_server"), m_accedi);
    m_riquadroRt = riquadro(QStringLiteral("Registratore"), QStringLiteral("stato_registratore"), nullptr);
    m_riquadroCoda = riquadro(QStringLiteral("Vendite"), QStringLiteral("stato_vendite"), m_tastoRifiutate);
    tutto->addLayout(stato);

    auto* griglia = new QGridLayout;
    griglia->setSpacing(12);
    auto comando = [&](int riga, int colonna, const QString& testo, const QString& nome, const QString& icona, const QColor& sfondo) {
        auto* b = tastoGrande(testo, nome, 110, sfondo, pagina, 15);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        b->setIconSize(QSize(36, 36));
        b->setProperty("disegno", icona);
        griglia->addWidget(b, riga, colonna);
        m_comandi << b;
        return b;
    };
    m_sincronizza = comando(0, 0, QStringLiteral(" Aggiorna\n prezzi e\n vendite"), QStringLiteral("sincronizza_ora"), QStringLiteral("aggiorna"), kBlu);
    m_sincronizza->setToolTip(QStringLiteral("Manda le vendite al server e prende articoli e prezzi nuovi. Lo fa già da sola ogni minuto"));
    m_tastoProvaRt = comando(0, 1, QStringLiteral(" Prova il\n registratore"), QStringLiteral("comando_prova_rt"), QStringLiteral("collegamento"), {});
    m_tastoProvaStampa = comando(0, 2, QStringLiteral(" Stampa\n di prova"), QStringLiteral("comando_prova_stampa"), QStringLiteral("ristampa"), {});
    m_controlla = comando(0, 3, QStringLiteral(" Cerca una\n versione\n nuova"), QStringLiteral("controlla_aggiornamento"), QStringLiteral("cerca"), {});
    m_installa = comando(0, 3, QStringLiteral(" Installa la\n versione\n nuova"), QStringLiteral("installa_aggiornamento"), QStringLiteral("importa"), kVerde);
    m_tastoSchermo = comando(1, 0, QString(), QStringLiteral("comando_schermo"), QStringLiteral("cassa"), {});
    auto* riduci = comando(1, 1, QStringLiteral(" Riduci\n a icona"), QStringLiteral("comando_riduci"), QStringLiteral("storna"), {});
    auto* riavviaCassa = comando(1, 2, QStringLiteral(" Riavvia\n la cassa"), QStringLiteral("comando_riavvia"), QStringLiteral("storico"), {});
    auto* chiudi = comando(1, 3, QStringLiteral(" Chiudi\n la cassa"), QStringLiteral("esci"), QStringLiteral("esci"), kArancio);
    for (int i = 0; i < 4; ++i)
        griglia->setColumnStretch(i, 1);
    tutto->addLayout(griglia, 1);

    connect(m_accedi, &QPushButton::clicked, this, &VistaImpostazioni::accedi);
    connect(m_tastoRifiutate, &QPushButton::clicked, this, &VistaImpostazioni::rimettiInCoda);
    connect(m_sincronizza, &QPushButton::clicked, this, &VistaImpostazioni::sincronizzaOra);
    connect(m_tastoProvaRt, &QPushButton::clicked, this, &VistaImpostazioni::provaRegistratore);
    connect(m_tastoProvaStampa, &QPushButton::clicked, this, &VistaImpostazioni::provaStampa);
    connect(m_controlla, &QPushButton::clicked, this, [this] {
        m_aggiornamentoChiesto = true;
        m_aggiornatore.controlla();
    });
    connect(m_installa, &QPushButton::clicked, this, &VistaImpostazioni::installazioneRichiesta);
    connect(m_tastoSchermo, &QPushButton::clicked, this, &VistaImpostazioni::cambiaSchermo);
    connect(riduci, &QPushButton::clicked, this, [this] { window()->showMinimized(); });
    connect(riavviaCassa, &QPushButton::clicked, this, &VistaImpostazioni::riavvia);
    connect(chiudi, &QPushButton::clicked, this, [this] { window()->close(); });
    return pagina;
}

QWidget* VistaImpostazioni::creaPaginaServer(QWidget* parent)
{
    auto* pagina = new QWidget(parent);
    auto* tutto = new QVBoxLayout(pagina);
    tutto->addWidget(creaGruppoServer(pagina));
    auto* gruppo = new QGroupBox(QStringLiteral("Questa cassa"), pagina);
    auto* l = new QHBoxLayout(gruppo);
    m_statoAccesso = new QLabel(gruppo);
    m_statoAccesso->setWordWrap(true);
    // Resta collegata da un'accensione all'altra: si toglie dalla gestione (Elimina cassa)
    auto* collega = new QPushButton(QStringLiteral("Collega la cassa…"), gruppo);
    collega->setObjectName("collega_cassa");
    connect(collega, &QPushButton::clicked, this, &VistaImpostazioni::accedi);
    l->addWidget(m_statoAccesso, 1);
    l->addWidget(collega);
    tutto->addWidget(gruppo);
    tutto->addStretch();
    auto* riga = new QHBoxLayout;
    riga->addStretch();
    riga->addWidget(tastoSalva(QStringLiteral("salva_impostazioni"), pagina));
    tutto->addLayout(riga);
    return pagina;
}

QWidget* VistaImpostazioni::creaPaginaAssistenza(QWidget* parent)
{
    auto* pagina = new QWidget(parent);
    auto* tutto = new QVBoxLayout(pagina);
    auto* gruppoInfo = new QGroupBox(QStringLiteral("Dove sono i dati"), pagina);
    auto* layoutInfo = new QVBoxLayout(gruppoInfo);
    m_info = new QLabel(gruppoInfo);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_info->setWordWrap(true);
    layoutInfo->addWidget(m_info);
    tutto->addWidget(gruppoInfo);

    auto* gruppoAgg = new QGroupBox(QStringLiteral("Aggiornamenti (versione installata %1)")
                                        .arg(QCoreApplication::applicationVersion()), pagina);
    auto* formAgg = new QFormLayout(gruppoAgg);
    m_statoAggiornamenti = new QLabel(gruppoAgg);
    m_statoAggiornamenti->setWordWrap(true);
    m_repository = new QLineEdit(m_imp.repositoryAggiornamenti, gruppoAgg);
    m_repository->setPlaceholderText(QStringLiteral("proprietario/repository su GitHub"));
    m_tokenAggiornamenti = new QLineEdit(m_imp.tokenAggiornamenti, gruppoAgg);
    m_tokenAggiornamenti->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_tokenAggiornamenti->setPlaceholderText(QStringLiteral("di solito vuoto"));
    formAgg->addRow(m_statoAggiornamenti);
    formAgg->addRow(QStringLiteral("Da dove"), m_repository);
    formAgg->addRow(QStringLiteral("Token"), m_tokenAggiornamenti);
    tutto->addWidget(gruppoAgg);

    auto* gruppoLog = new QGroupBox(QStringLiteral("Cosa è successo"), pagina);
    auto* layoutLog = new QVBoxLayout(gruppoLog);
    m_log = new QPlainTextEdit(gruppoLog);
    m_log->setReadOnly(true);
    m_log->setMinimumHeight(60);
    QScroller::grabGesture(m_log->viewport(), QScroller::TouchGesture);
    layoutLog->addWidget(m_log);
    tutto->addWidget(gruppoLog, 1);

    auto* riga = new QHBoxLayout;
    riga->addStretch();
    riga->addWidget(tastoSalva(QStringLiteral("salva_assistenza"), pagina));
    tutto->addLayout(riga);
    return pagina;
}

QPushButton* VistaImpostazioni::tastoSalva(const QString& nome, QWidget* parent)
{
    auto* b = tastoGrande(QStringLiteral("Salva"), nome, 58, kVerde, parent, 16);
    b->setMinimumWidth(220);
    connect(b, &QPushButton::clicked, this, &VistaImpostazioni::salva);
    return b;
}

void VistaImpostazioni::scriviRiquadro(const Riquadro& r, const QString& stato, const QString& dettaglio, const QColor& colore)
{
    r.stato->setText(stato);
    r.stato->setStyleSheet(QStringLiteral("color: %1;").arg(colore.name()));
    r.dettaglio->setText(dettaglio);
}

void VistaImpostazioni::impostaStatoRegistratore(const QString& stato, const QString& dettaglio, bool bene)
{
    if (m_riquadroRt.stato)
        scriviRiquadro(m_riquadroRt, stato, dettaglio, bene ? coloriAttuali().testo : coloriAttuali().pericolo);
}

void VistaImpostazioni::aggiornaCassa(bool configurato, bool autenticato, const QString& ultimoSync)
{
    const auto& c = coloriAttuali();
    if (!configurato)
        scriviRiquadro(m_riquadroServer, QStringLiteral("Senza server"), QStringLiteral("La cassa vende lo stesso, da sola."), c.pericolo);
    else if (!autenticato)
        scriviRiquadro(m_riquadroServer, QStringLiteral("Non collegata"), QStringLiteral("Le vendite aspettano qui."), c.pericolo);
    else
        scriviRiquadro(m_riquadroServer, QStringLiteral("Collegata"),
                       QStringLiteral("È la %1. Prezzi aggiornati: %2").arg(m_imp.terminale, ultimoSync), c.testo);
    m_accedi->setText(configurato ? QStringLiteral("Collega la cassa") : QStringLiteral("Cerca il server"));
    m_accedi->setVisible(!autenticato);

    const int coda = m_archivio.contaDaInviare();
    const int rifiutate = m_archivio.contaDaVerificare();
    const QString articoli = QStringLiteral("%1 articoli in archivio").arg(m_archivio.contaArticoli());
    if (rifiutate > 0)
        scriviRiquadro(m_riquadroCoda, rifiutate == 1 ? QStringLiteral("1 rifiutata") : QStringLiteral("%1 rifiutate").arg(rifiutate),
                       QStringLiteral("Il server non le ha accettate: vedi Vendite."), c.pericolo);
    else if (coda > 0)
        scriviRiquadro(m_riquadroCoda, coda == 1 ? QStringLiteral("1 da inviare") : QStringLiteral("%1 da inviare").arg(coda), articoli, c.pericolo);
    else
        scriviRiquadro(m_riquadroCoda, QStringLiteral("Tutte inviate"), articoli, c.testo);
    m_tastoRifiutate->setVisible(rifiutate > 0);

    m_tastoSchermo->setText(window()->isFullScreen() ? QStringLiteral(" Metti in\n finestra") : QStringLiteral(" Metti a\n schermo\n intero"));
    // Icone del colore della scritta, anche dopo un cambio di stile
    for (auto* b : m_comandi)
        b->setIcon(iconaMenu(b->property("disegno").toString(), b->styleSheet().isEmpty() ? c.testo : QColor(Qt::white), 72));
}

void VistaImpostazioni::mostraEsito(const QString& testo, bool bene)
{
    if (!m_esito)
        return;
    m_esito->setStyleSheet(bene ? QString() : QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));
    m_esito->setText(testo);
}

void VistaImpostazioni::sincronizzaOra()
{
    log(QStringLiteral("Sincronizzazione avviata"));
    mostraEsito(QStringLiteral("Parlo col server…"), true);
    m_syncChiesta = true;
    m_sync.sincronizza();
}

void VistaImpostazioni::rimettiInCoda()
{
    const int n = m_archivio.rimettiInCoda();
    log(QStringLiteral("%1 operazioni rimesse in coda").arg(n));
    aggiorna();
    if (n > 0)
        sincronizzaOra();
}

void VistaImpostazioni::cambiaSchermo()
{
    const bool intero = !window()->isFullScreen();
    mostraFinestra(window(), intero);
    m_imp.schermo = sceltaSchermo(intero, schermoTouch());
    emit impostazioniCambiate(m_imp);
    mostraEsito(intero ? QStringLiteral("Schermo intero: per uscire, «Metti in finestra» o «Chiudi la cassa».")
                       : QStringLiteral("In finestra: si vedono la barra del computer e la X per chiudere."), true);
    aggiorna();
}

void VistaImpostazioni::riavvia()
{
    // Gli stessi argomenti di adesso, senza quelli che valgono una volta sola
    QStringList argomenti = QCoreApplication::arguments().mid(1);
    for (const auto* unaVolta : {"--prima-installazione", "--conferma-avvio", "--dopo-aggiornamento"})
        argomenti.removeAll(QLatin1String(unaVolta));
    if (window()->close())   // chiede conferma se c'è uno scontrino in corso
        QProcess::startDetached(QCoreApplication::applicationFilePath(), argomenti);   // aspetta che questa abbia chiuso (mdr-cassa.lock)
}

namespace {

// Pagamenti della cassa, nell'ordine della tabella.
const QList<TipoPagamento> kPagamentiRt{TipoPagamento::Contanti, TipoPagamento::Carta,      TipoPagamento::Bancomat,
                                        TipoPagamento::Satispay, TipoPagamento::BuonoPasto, TipoPagamento::NonRiscosso};

// Tabella "(520) Modalità pagamento" della K3-F del negozio (configurazione del 17/12/2026):
// paymentType = numero della riga.
const QStringList kTabellaPagamentiRt{
    QStringLiteral("Contanti"),           QStringLiteral("Assegni"),           QStringLiteral("Carta di credito"),
    QStringLiteral("Pagamento generico"), QStringLiteral("Buono pasto"),       QStringLiteral("Sospeso (non riscosso)"),
    QStringLiteral("Credito"),            QStringLiteral("Pagamento digitale"), QStringLiteral("Custom Pay"),
    QStringLiteral("Pagamento"),          QStringLiteral("Non risc. servizi"), QStringLiteral("Non risc. fatture"),
    QStringLiteral("Non risc. DCR-SSN"),  QStringLiteral("Sconto a pagare")};

QComboBox* sceltaPagamentoRt(int valore, QWidget* parent)
{
    auto* c = new QComboBox(parent);
    for (int i = 0; i < kTabellaPagamentiRt.size(); ++i)
        c->addItem(QStringLiteral("%1 – %2").arg(i + 1).arg(kTabellaPagamentiRt[i]), i + 1);
    int i = c->findData(valore);
    if (i < 0) {   // salvato a mano un numero che sul registratore non c'è: si mostra, non si perde
        c->addItem(QStringLiteral("%1 – non presente sul registratore").arg(valore), valore);
        i = c->count() - 1;
    }
    c->setCurrentIndex(i);
    return c;
}

QString etichettaAliquota(const QString& chiave)
{
    bool numero = false;
    const int bp = chiave.toInt(&numero);
    return numero ? QStringLiteral("IVA %1%").arg(QLocale(QLocale::Italian).toString(bp / 100.0, 'g', 4))
                  : QStringLiteral("Natura %1").arg(chiave);
}

QSpinBox* casellaNumero(int minimo, int massimo, int valore, const QString& testoMinimo, QWidget* parent)
{
    auto* c = new QSpinBox(parent);
    c->setRange(minimo, massimo);
    c->setValue(valore);
    if (!testoMinimo.isEmpty())
        c->setSpecialValueText(testoMinimo);   // al valore minimo si legge il testo, non il numero
    c->setButtonSymbols(QAbstractSpinBox::PlusMinus);
    return c;
}

} // namespace

// Collegamento e prove: solo la cassa emette scontrini. Una cassa di riserva usa la rete, così può
// prendere il registratore di una cassa guasta senza spostare cavi.
QWidget* VistaImpostazioni::creaPaginaRegistratore(QWidget* parent)
{
    auto* pagina = new QWidget(parent);
    auto* tutto = new QVBoxLayout(pagina);
    auto* colonne = new QHBoxLayout;
    tutto->addLayout(colonne, 1);
    auto* gruppoRt = new QGroupBox(QStringLiteral("Collegamento"), pagina);
    auto* formRt = new QFormLayout(gruppoRt);
    auto* gruppoProve = new QGroupBox(QStringLiteral("Prove e scelte"), pagina);
    auto* prove = new QVBoxLayout(gruppoProve);
    m_rtConnessione = new QComboBox(gruppoRt);
    m_rtConnessione->setObjectName("rt_connessione");
    for (auto c : {ConnessioneRt::Simulatore, ConnessioneRt::Usb, ConnessioneRt::Rete})
        m_rtConnessione->addItem(nomeConnessione(c), static_cast<int>(c));
    m_rtConnessione->setCurrentIndex(m_rtConnessione->findData(static_cast<int>(m_imp.rtConnessione)));
    m_rtPorta = new QLineEdit(m_imp.rtPorta, gruppoRt);
    m_rtPorta->setObjectName("rt_porta");
    m_rtPorta->setPlaceholderText(QStringLiteral("es. COM3"));
    m_rtIndirizzo = new QLineEdit(m_imp.rtIndirizzo, gruppoRt);
    m_rtIndirizzo->setObjectName("rt_indirizzo");
    m_rtIndirizzo->setPlaceholderText(QStringLiteral("es. 192.168.1.108"));
    m_rtIndirizzo->setToolTip(QStringLiteral("https://… se il registratore vuole HTTPS"));
    m_rtUtente = new QLineEdit(m_imp.rtUtente, gruppoRt);
    m_rtUtente->setObjectName("rt_utente");
    m_rtUtente->setPlaceholderText(QStringLiteral("di solito la matricola"));
    m_rtPassword = new QLineEdit(m_imp.rtPassword, gruppoRt);
    m_rtPassword->setObjectName("rt_password");
    m_rtPassword->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_rtPassword->setPlaceholderText(QStringLiteral("di solito la matricola"));
    m_rtModalitaProva = new QCheckBox(QStringLiteral("Modalità prova: scontrini NON fiscali"), gruppoProve);
    m_rtModalitaProva->setObjectName("rt_modalita_prova");
    m_rtModalitaProva->setChecked(m_imp.rtProva);
    m_rtModalitaProva->setToolTip(QStringLiteral(
        "Per provare un registratore già in servizio: al posto dello scontrino stampa un documento "
        "gestionale non fiscale con le stesse righe. Le vendite NON vengono registrate né inviate al "
        "server; resi, annulli e chiusura Z sono bloccati. Vale dal riavvio della cassa."));
    m_rtProva = new QPushButton(QStringLiteral("Prova collegamento"), gruppoProve);
    m_rtProva->setObjectName("rt_prova");
    m_rtProvaStampa = new QPushButton(QStringLiteral("Prova stampa"), gruppoProve);
    m_rtProvaStampa->setObjectName("rt_prova_stampa");
    m_rtProvaStampa->setToolTip(QStringLiteral("Stampa due righe NON fiscali: dice se il registratore "
                                               "accetta le stampe dalla rete"));
    m_rtBarcode = new QCheckBox(QStringLiteral("Codice a barre sullo scontrino"), gruppoProve);
    m_rtBarcode->setObjectName("rt_barcode");
    m_modoBarcode = m_imp.rtBarcode;
    m_rtBarcode->setChecked(m_imp.rtBarcode > 0);
    m_rtBarcode->setToolTip(QStringLiteral("Letto col lettore alla cassa apre lo scontrino, anche di giorni fa: per resi e cambi. "
                                           "Si accende con «Prova barcode». Vale dal riavvio della cassa."));
    m_rtProvaBarcode = new QPushButton(QStringLiteral("Prova barcode"), gruppoProve);
    m_rtProvaBarcode->setObjectName("rt_prova_barcode");
    m_rtProvaBarcode->setToolTip(QStringLiteral("Stampa un codice a barre su un foglietto NON fiscale e chiede se è uscito bene"));
    for (auto* b : {m_rtProva, m_rtProvaStampa, m_rtProvaBarcode})
        prove->addWidget(b);
    prove->addSpacing(8);
    prove->addWidget(m_rtBarcode);
    prove->addWidget(m_rtModalitaProva);
    prove->addStretch();
    formRt->addRow(QStringLiteral("Collegamento"), m_rtConnessione);
    formRt->addRow(QStringLiteral("Porta USB"), m_rtPorta);
    formRt->addRow(QStringLiteral("Indirizzo IP"), m_rtIndirizzo);
    formRt->addRow(QStringLiteral("Utente"), m_rtUtente);
    formRt->addRow(QStringLiteral("Password"), m_rtPassword);
    connect(m_rtProva, &QPushButton::clicked, this, &VistaImpostazioni::provaRegistratore);
    connect(m_rtProvaStampa, &QPushButton::clicked, this, &VistaImpostazioni::provaStampa);
    connect(m_rtProvaBarcode, &QPushButton::clicked, this, &VistaImpostazioni::provaBarcode);
    // Senza prova non si sa come scriverlo: la spunta porta alla prova
    connect(m_rtBarcode, &QCheckBox::clicked, this, [this](bool acceso) {
        if (acceso && m_modoBarcode == 0) {
            m_rtBarcode->setChecked(false);
            provaBarcode();
        }
    });
    colonne->addWidget(gruppoRt, 3);
    colonne->addWidget(gruppoProve, 2);

    auto* riga = new QHBoxLayout;
    riga->addWidget(nota(QStringLiteral("Utente e password valgono appena salvati, il resto dopo «Riavvia la cassa»."), pagina), 1);
    riga->addWidget(tastoSalva(QStringLiteral("salva_registratore"), pagina));
    tutto->addLayout(riga);
    return pagina;
}

QWidget* VistaImpostazioni::creaPaginaPagamenti(QWidget* parent)
{
    auto* pagina = new QWidget(parent);
    auto* tutto = new QVBoxLayout(pagina);
    auto* colonne = new QHBoxLayout;
    auto* destra = new QVBoxLayout;
    tutto->addLayout(colonne, 1);
    // Pagamenti: numero della riga nella tabella "(520) Modalità pagamento" del registratore.
    const auto conf = ConfigurazioneCustom::daTesto(m_imp.rtPagamenti, m_imp.rtAliquote);
    auto* gruppoPag = new QGroupBox(QStringLiteral("Pagamenti sul registratore"), pagina);
    auto* layoutPag = new QVBoxLayout(gruppoPag);
    m_rtPagamenti = new QTableWidget(kPagamentiRt.size(), 2, gruppoPag);
    m_rtPagamenti->setObjectName("rt_pagamenti");
    m_rtPagamenti->setHorizontalHeaderLabels(
        {QStringLiteral("Pagamento"), QStringLiteral("Sul registratore")});
    m_rtPagamenti->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_rtPagamenti->verticalHeader()->setVisible(false);
    m_rtPagamenti->setSelectionMode(QAbstractItemView::NoSelection);
    for (int i = 0; i < kPagamentiRt.size(); ++i) {
        const auto tipo = kPagamentiRt[i];
        m_rtPagamenti->setItem(i, 0, cella(nomePagamento(tipo)));
        m_rtPagamenti->setCellWidget(i, 1, sceltaPagamentoRt(conf.pagamenti.value(tipo, 1), m_rtPagamenti));
    }
    m_rtPagamenti->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auto* notaPag = new QLabel(QStringLiteral("Righe della tabella \"(520) Modalità pagamento\" del registratore."),
                               gruppoPag);
    notaPag->setWordWrap(true);
    layoutPag->addWidget(m_rtPagamenti);
    layoutPag->addWidget(notaPag);
    colonne->addWidget(gruppoPag, 1);

    // Aliquote: codice IVA del registratore da mandare su ogni riga (idVat). "dal reparto" = non
    // si manda, decide il reparto programmato sul registratore.
    QStringList chiavi{QStringLiteral("2200"), QStringLiteral("1000"), QStringLiteral("500"), QStringLiteral("400")};
    for (const auto& r : m_archivio.reparti()) {
        const QString k = r.iva.natura.isEmpty() ? QString::number(r.iva.basisPoints) : r.iva.natura.toUpper();
        if (!chiavi.contains(k))
            chiavi << k;
    }
    for (auto it = conf.aliquote.cbegin(); it != conf.aliquote.cend(); ++it)
        if (!chiavi.contains(it.key()))
            chiavi << it.key();
    auto* gruppoAliq = new QGroupBox(QStringLiteral("Aliquote IVA sul registratore"), pagina);
    auto* layoutAliq = new QVBoxLayout(gruppoAliq);
    m_rtAliquote = new QTableWidget(chiavi.size(), 2, gruppoAliq);
    m_rtAliquote->setObjectName("rt_aliquote");
    m_rtAliquote->setHorizontalHeaderLabels({QStringLiteral("Aliquota"), QStringLiteral("Codice IVA RT")});
    m_rtAliquote->verticalHeader()->setVisible(false);
    m_rtAliquote->setSelectionMode(QAbstractItemView::NoSelection);
    for (int i = 0; i < chiavi.size(); ++i) {
        auto* voce = cella(etichettaAliquota(chiavi[i]));
        voce->setData(Qt::UserRole, chiavi[i]);
        m_rtAliquote->setItem(i, 0, voce);
        m_rtAliquote->setCellWidget(i, 1, casellaNumero(0, 12, conf.aliquote.value(chiavi[i], 0),
                                                        QStringLiteral("dal reparto"), m_rtAliquote));
    }
    m_rtAliquote->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_rtAliquote->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auto* notaAliq = new QLabel(QStringLiteral("Codice della tabella \"(016) Aliquote IVA\" del registratore "
                                               "(1 = 22%, 2 = 10%, 3 = 4%…). \"dal reparto\": decide il reparto "
                                               "programmato sul registratore."),
                                gruppoAliq);
    notaAliq->setWordWrap(true);
    layoutAliq->addWidget(m_rtAliquote);
    layoutAliq->addWidget(notaAliq);
    destra->addWidget(gruppoAliq, 3);
    destra->addWidget(creaGruppoReparti(pagina), 2);
    colonne->addLayout(destra, 1);

    auto* riga = new QHBoxLayout;
    riga->addWidget(nota(QStringLiteral("Vale dopo «Riavvia la cassa»."), pagina), 1);
    riga->addWidget(tastoSalva(QStringLiteral("salva_pagamenti"), pagina));
    tutto->addLayout(riga);
    return pagina;
}

// Reparti come li conosce il gestionale (numero sul registratore e IVA).
QWidget* VistaImpostazioni::creaGruppoReparti(QWidget* parent)
{
    auto* gruppoReparti = new QGroupBox(QStringLiteral("Reparti"), parent);
    auto* layoutReparti = new QVBoxLayout(gruppoReparti);
    m_reparti = new QTableWidget(0, 3, gruppoReparti);
    m_reparti->setObjectName("reparti_registratore");
    m_reparti->setHorizontalHeaderLabels({QStringLiteral("N."), QStringLiteral("Descrizione"), QStringLiteral("IVA")});
    m_reparti->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_reparti->verticalHeader()->setVisible(false);
    m_reparti->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layoutReparti->addWidget(m_reparti);
    return gruppoReparti;
}

QString VistaImpostazioni::testoPagamentiRt() const
{
    QStringList parti;
    for (int i = 0; i < kPagamentiRt.size(); ++i) {
        const int n = static_cast<QComboBox*>(m_rtPagamenti->cellWidget(i, 1))->currentData().toInt();
        parti << QStringLiteral("%1=%2").arg(chiavePagamento(kPagamentiRt[i])).arg(n);
    }
    return parti.join(QStringLiteral("; "));
}

QString VistaImpostazioni::testoAliquoteRt() const
{
    QStringList parti;
    for (int i = 0; i < m_rtAliquote->rowCount(); ++i) {
        const int codice = static_cast<QSpinBox*>(m_rtAliquote->cellWidget(i, 1))->value();
        if (codice > 0)
            parti << QStringLiteral("%1=%2").arg(m_rtAliquote->item(i, 0)->data(Qt::UserRole).toString()).arg(codice);
    }
    return parti.join(QStringLiteral("; "));
}

void VistaImpostazioni::log(const QString& riga)
{
    m_log->appendPlainText(QStringLiteral("%1  %2").arg(QTime::currentTime().toString("HH:mm:ss"), riga));
}

void VistaImpostazioni::serverRitrovato(const QString& indirizzo)
{
    if (indirizzo.isEmpty() || indirizzo == m_imp.server)
        return;
    log(QStringLiteral("Server ritrovato in rete: %1 (prima %2)").arg(indirizzo, m_imp.server));
    m_imp.server = indirizzo;
    m_server->setText(indirizzo);
    emit impostazioniCambiate(m_imp);
    aggiorna();
}

void VistaImpostazioni::salva()
{
    // "192.168.1.10" basta: diventa http://192.168.1.10:8000
    const auto server = RicercaServer::completaIndirizzo(m_server->text());
    if (!server.isEmpty()) {
        const QUrl url(server, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty()
            || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
            QMessageBox::warning(this, QStringLiteral("Impostazioni"),
                                 QStringLiteral("Indirizzo del server non valido: es. 192.168.1.10 oppure "
                                                "http://192.168.1.10:8000"));
            return;
        }
        m_server->setText(server);
        if (m_apiKey->text().trimmed().isEmpty()) {
            // La chiave la dà il server (/mdr/presentazione): si salva quando arriva
            m_statoServer->show();
            m_statoServer->setText(QStringLiteral("Chiedo la chiave al server %1…").arg(server));
            m_ricerca->chiedi(QUrl(server));
            return;
        }
    }
    auto connessione = m_imp.rtConnessione;
    QString porta = m_imp.rtPorta;
    QString indirizzo = m_imp.rtIndirizzo;
    if (m_rtConnessione) {
        connessione = static_cast<ConnessioneRt>(m_rtConnessione->currentData().toInt());
        porta = m_rtPorta->text().trimmed().toUpper();
        indirizzo = m_rtIndirizzo->text().trimmed();
        if (connessione == ConnessioneRt::Usb && porta.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Impostazioni"),
                                 QStringLiteral("Indicare la porta COM del registratore, es. COM3."));
            return;
        }
        if (connessione == ConnessioneRt::Rete && !indirizzoRtValido(indirizzo)) {
            QMessageBox::warning(this, QStringLiteral("Impostazioni"),
                                 QStringLiteral("Indirizzo IP del registratore non valido, es. 192.168.1.50."));
            return;
        }
    }
    const bool serverCambiato = server != m_imp.server;
    m_imp.server = server;
    m_imp.apiKey = m_apiKey->text().trimmed();
    m_imp.repositoryAggiornamenti = m_repository->text().trimmed();
    m_imp.tokenAggiornamenti = m_tokenAggiornamenti->text().trimmed();
    m_imp.rtConnessione = connessione;
    m_imp.rtPorta = porta;
    m_imp.rtIndirizzo = indirizzo;
    if (m_rtUtente) {
        m_imp.rtUtente = m_rtUtente->text().trimmed();
        m_imp.rtPassword = m_rtPassword->text();
    }
    if (m_rtModalitaProva) {
        const bool prova = m_rtModalitaProva->isChecked();
        if (prova != m_imp.rtProva)
            log(prova ? QStringLiteral("Modalità prova ATTIVATA: vale dal riavvio della cassa")
                      : QStringLiteral("Modalità prova tolta: dal riavvio la cassa emette scontrini fiscali"));
        m_imp.rtProva = prova;
        m_imp.rtBarcode = m_rtBarcode->isChecked() ? m_modoBarcode : 0;
    }
    if (m_rtPagamenti) {
        const auto conf = ConfigurazioneCustom::daTesto(testoPagamentiRt(), testoAliquoteRt());
        m_imp.rtPagamenti = conf.testoPagamenti();
        m_imp.rtAliquote = conf.testoAliquote();
    }
    if (serverCambiato)
        m_imp.refreshToken.clear();   // la sessione vale solo per il server su cui è stata aperta
    if (m_rtPorta)
        m_rtPorta->setText(porta);
    emit impostazioniCambiate(m_imp);
    log(QStringLiteral("Impostazioni salvate"));
    mostraEsito(QStringLiteral("Salvato."), true);
    aggiorna();
}

void VistaImpostazioni::cercaServer()
{
    if (m_ricerca->inCorso())
        return;
    m_statoServer->show();
    m_statoServer->setText(QStringLiteral("Cerco il server nella rete del negozio…"));
    // Porta di un indirizzo già scritto (es. :8100), altrimenti quella solita
    const QUrl scritto(RicercaServer::completaIndirizzo(m_server->text()));
    m_ricerca->cerca(quint16(scritto.port(RicercaServer::portaPredefinita)));
}

void VistaImpostazioni::aggiornaCampiRt()
{
    const auto c = static_cast<ConnessioneRt>(m_rtConnessione->currentData().toInt());
    m_rtPorta->setEnabled(c == ConnessioneRt::Usb);
    m_rtIndirizzo->setEnabled(c == ConnessioneRt::Rete);
    m_rtUtente->setEnabled(c == ConnessioneRt::Rete);
    m_rtPassword->setEnabled(c == ConnessioneRt::Rete);
    m_rtPagamenti->setEnabled(c == ConnessioneRt::Rete);
    m_rtAliquote->setEnabled(c == ConnessioneRt::Rete);
    m_rtModalitaProva->setEnabled(c == ConnessioneRt::Rete);
    m_rtProvaStampa->setEnabled(c == ConnessioneRt::Rete);
    m_rtProva->setEnabled(c == ConnessioneRt::Rete);
    m_rtBarcode->setEnabled(c == ConnessioneRt::Rete);
    m_rtProvaBarcode->setEnabled(c == ConnessioneRt::Rete);
    for (auto* b : {m_tastoProvaRt, m_tastoProvaStampa})
        b->setEnabled(c == ConnessioneRt::Rete);
}

bool VistaImpostazioni::indirizzoRtValido(const QString& indirizzo)
{
    // "192.168.1.50", "192.168.1.50:8080", anche con "http://" o "https://" davanti.
    QString senzaSchema = indirizzo;
    for (const auto schema : {QLatin1String("https://"), QLatin1String("http://")})
        if (senzaSchema.startsWith(schema, Qt::CaseInsensitive))
            senzaSchema = senzaSchema.mid(schema.size());
    const auto parti = senzaSchema.split(QLatin1Char(':'));
    if (parti.size() > 2 || QHostAddress(parti[0]).protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    if (parti.size() == 2) {
        const int porta = parti[1].toInt();
        return porta > 0 && porta < 65536;
    }
    return true;
}

void VistaImpostazioni::provaRegistratore()
{
    const QString indirizzo = m_rtIndirizzo->text().trimmed();
    if (!indirizzoRtValido(indirizzo)) {
        QMessageBox::warning(this, QStringLiteral("Registratore"),
                             QStringLiteral("Indirizzo IP del registratore non valido, es. 192.168.1.50."));
        return;
    }
    // Solo letture (getInfo e queryPrinterStatus), con i valori dei campi anche se non salvati.
    // Richieste e risposte vanno nello stesso registro della cassa: <dati>/registratore/rt-AAAAMMGG.log
    std::unique_ptr<TrasportoRt> trasporto =
        std::make_unique<TrasportoHttpCustom>(indirizzo, m_rtUtente->text().trimmed(), m_rtPassword->text());
    QString fileRegistro;
    if (m_archivio.percorso() != QLatin1String(":memory:")) {
        auto registro = std::make_unique<TrasportoConRegistro>(
            std::move(trasporto), QFileInfo(m_archivio.percorso()).absoluteDir().filePath(QStringLiteral("registratore")));
        registro->nota(QStringLiteral("Prova collegamento da Impostazioni: %1").arg(indirizzo));
        fileRegistro = registro->fileDiOggi();
        trasporto = std::move(registro);
    }
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::daTesto(testoPagamentiRt(), testoAliquoteRt()));
    QString errore;
    const bool ok = rt.leggiInformazioni(&errore, 5000);
    const EsitoFiscale stato = ok ? rt.stato() : EsitoFiscale{};
    // Aliquote programmate sul registratore, confrontate con l'IVA dei reparti del gestionale.
    QMap<int, int> aliquote;
    QStringList avvisi;
    QList<RigaIvaRt> esenzioni;
    if (ok) {
        const auto conf = ConfigurazioneCustom::daTesto(testoPagamentiRt(), testoAliquoteRt());
        aliquote = rt.aliquoteProgrammate();
        QList<QPair<int, AliquotaIva>> reparti;
        for (const auto& r : m_archivio.reparti())
            reparti << qMakePair(r.numero, r.iva);
        avvisi = controllaAliquote(aliquote, reparti, conf);
        // Aliquote a 0%: natura di esenzione impostata sul registratore (getVatRate)
        esenzioni = rt.righeIva(codiciAZero(aliquote, conf));
        avvisi << controllaEsenzioni(esenzioni);
    }
    QGuiApplication::restoreOverrideCursor();
    const QString dove = fileRegistro.isEmpty() ? QString()
                                                : QStringLiteral("\n\nRegistro: %1").arg(QDir::toNativeSeparators(fileRegistro));
    if (ok) {
        log(QStringLiteral("Registratore %1 raggiungibile%2")
                .arg(rt.matricola(), stato.ok ? QString() : QStringLiteral(" — stato: ") + stato.errore));
        for (const auto& a : avvisi)
            log(QStringLiteral("IVA: %1").arg(a));
        QString testo = rt.descrizioneInformazioni()
                      + QStringLiteral("\nStato: %1").arg(stato.ok ? QStringLiteral("pronto") : stato.errore);
        if (!aliquote.isEmpty())
            testo += QStringLiteral("\nAliquote sul registratore: %1").arg(descriviAliquote(aliquote));
        for (const auto& e : esenzioni) {
            testo += QLatin1Char('\n') + descriviEsenzione(e);
            log(descriviEsenzione(e));
        }
        if (!avvisi.isEmpty())
            testo += QStringLiteral("\n\nATTENZIONE, IVA:\n• ") + avvisi.join(QStringLiteral("\n• "));
        testo += dove;
        if (stato.ok && avvisi.isEmpty())
            QMessageBox::information(this, QStringLiteral("Registratore"), testo);
        else
            QMessageBox::warning(this, QStringLiteral("Registratore"), testo);
    } else {
        log(QStringLiteral("Registratore %1: %2").arg(indirizzo, errore));
        QMessageBox::warning(this, QStringLiteral("Registratore"), errore + dove);
    }
}

void VistaImpostazioni::provaStampa()
{
    const QString indirizzo = m_rtIndirizzo->text().trimmed();
    if (!indirizzoRtValido(indirizzo)) {
        QMessageBox::warning(this, QStringLiteral("Registratore"),
                             QStringLiteral("Indirizzo IP del registratore non valido, es. 192.168.1.50."));
        return;
    }
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    StampanteCustomXml rt(std::make_unique<TrasportoHttpCustom>(indirizzo, m_rtUtente->text().trimmed(),
                                                                m_rtPassword->text()),
                          ConfigurazioneCustom::predefinita());
    const auto e = rt.provaStampa();
    QGuiApplication::restoreOverrideCursor();
    if (e.ok) {
        log(QStringLiteral("Prova stampa riuscita su %1").arg(indirizzo));
        QMessageBox::information(this, QStringLiteral("Registratore"),
                                 QStringLiteral("Il registratore ha stampato la prova (documento NON fiscale)."));
    } else {
        log(QStringLiteral("Prova stampa su %1: %2").arg(indirizzo, e.errore));
        QMessageBox::warning(this, QStringLiteral("Registratore"), e.errore);
    }
}

void VistaImpostazioni::provaBarcode()
{
    const QString indirizzo = m_rtIndirizzo->text().trimmed();
    if (!indirizzoRtValido(indirizzo)) {
        QMessageBox::warning(this, QStringLiteral("Registratore"),
                             QStringLiteral("Indirizzo IP del registratore non valido, es. 192.168.1.50."));
        return;
    }
    StampanteCustomXml rt(std::make_unique<TrasportoHttpCustom>(indirizzo, m_rtUtente->text().trimmed(),
                                                                m_rtPassword->text()),
                          ConfigurazioneCustom::predefinita());
    for (int modo = 1; modo <= kModiBarcode; ++modo) {
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        const auto e = rt.provaBarcode(modo);
        QGuiApplication::restoreOverrideCursor();
        if (!e.ok) {
            log(QStringLiteral("Prova barcode %1: %2").arg(modo).arg(e.errore));
            if (e.incerto) {   // non risponde, carta finita...: gli altri modi non c'entrano
                QMessageBox::warning(this, QStringLiteral("Prova barcode"), e.errore);
                return;
            }
            continue;
        }
        if (QMessageBox::question(this, QStringLiteral("Prova barcode"),
                                  QStringLiteral("È uscito un foglietto NON fiscale con scritto «PROVA CODICE A BARRE %1».\n\n"
                                                 "C'è un codice a barre con sotto il numero 9912345678909?\n"
                                                 "(Provare anche a leggerlo col lettore, per esempio nel Blocco note.)").arg(modo))
            == QMessageBox::Yes) {
            m_modoBarcode = modo;
            m_rtBarcode->setChecked(true);
            log(QStringLiteral("Prova barcode: il registratore stampa col modo %1").arg(modo));
            QMessageBox::information(this, QStringLiteral("Prova barcode"),
                                     QStringLiteral("Bene. Premere «Salva» e riavviare la cassa: da lì in poi ogni scontrino "
                                                    "ha il suo codice a barre in fondo."));
            return;
        }
    }
    m_modoBarcode = 0;
    m_rtBarcode->setChecked(false);
    QMessageBox::information(this, QStringLiteral("Prova barcode"),
                             QStringLiteral("Il registratore non ha stampato nessun codice a barre: gli scontrini restano senza. "
                                            "Si ritrovano lo stesso scrivendo il numero in Vendite."));
}

void VistaImpostazioni::accedi()
{
    if (!m_sync.configurato() && m_paginaServer) {
        m_schede->setCurrentWidget(m_paginaServer);   // cassa senza server: prima si cerca quello
        cercaServer();
        return;
    }
    if (!m_sync.configurato()) {
        QMessageBox::information(this, QStringLiteral("Accesso"),
                                 QStringLiteral("Prima «Cerca il server» e Salva."));
        return;
    }
    if (m_postazione != Postazione::Cassa) {
        emit accessoRichiesto();
        return;
    }
    DialogoCollegaCassa d(QUrl(m_imp.server), m_imp.apiKey, m_imp.terminale, this);
    // Le operazioni in coda portano il codice di questa cassa: come un'altra il server le rifiuterebbe
    if (const int inCoda = m_archivio.contaDaInviare() + m_archivio.contaDaVerificare(); inCoda > 0)
        d.bloccaCodice(QStringLiteral("Ci sono %1 operazioni di %2 non ancora arrivate al server: per ora questo PC può essere "
                                      "solo %2.").arg(inCoda).arg(m_imp.terminale));
    if (d.exec() != QDialog::Accepted)
        return;
    m_imp.terminale = d.codice();
    m_imp.email = d.account();
    m_imp.refreshToken = d.refreshToken();
    m_sync.client().impostaRefreshToken(m_imp.refreshToken);
    log(QStringLiteral("Cassa collegata al server come %1").arg(m_imp.terminale));
    mostraEsito(QStringLiteral("Cassa collegata al server come %1.").arg(m_imp.terminale), true);
    emit impostazioniCambiate(m_imp);
    aggiorna();
    m_sync.sincronizza();
}

void VistaImpostazioni::esci()
{
    m_sync.esci();
    log(QStringLiteral("Disconnesso dal server"));
}

void VistaImpostazioni::aggiornaStatoAggiornamenti()
{
    using S = Aggiornatore::Stato;
    const auto stato = m_aggiornatore.stato();
    const QString nomeTasto = m_postazione == Postazione::Cassa ? QStringLiteral("Installa la versione nuova") : m_installa->text();
    QString testo;
    switch (stato) {
    case S::Fermo:        testo = m_aggiornatore.ultimoMessaggio(); break;
    case S::Controllo:    testo = QStringLiteral("Controllo in corso…"); break;
    case S::Scaricamento: testo = QStringLiteral("Scaricamento… %1%").arg(m_aggiornatore.percentuale()); break;
    case S::Pronto:       testo = (pcDelServer()
                              ? QStringLiteral("<b>Versione %1 pronta</b>: «%2» fa una copia dei dati e poi aggiorna "
                                               "server e programmi.")
                              : QStringLiteral("<b>Versione %1 pronta</b>: si installa da sola alla prossima accensione, quando "
                                               "il server è aggiornato, o subito con «%2».")).arg(m_aggiornatore.versionePronta(), nomeTasto);
                          break;
    case S::Errore:       testo = m_aggiornatore.ultimoMessaggio(); break;
    }
    m_statoAggiornamenti->setText(testo.isEmpty() ? QStringLiteral("Nessun controllo eseguito") : testo);
    m_controlla->setEnabled(stato != S::Controllo && stato != S::Scaricamento && m_aggiornatore.configurato());
    m_installa->setEnabled(stato == S::Pronto);
    if (m_postazione == Postazione::Cassa) {   // un tasto solo: cerca, e quando c'è installa
        m_installa->setVisible(stato == S::Pronto);
        m_controlla->setVisible(stato != S::Pronto);
        if (m_aggiornamentoChiesto && !testo.isEmpty())
            mostraEsito(testo, stato != S::Errore);
        if (stato != S::Controllo && stato != S::Scaricamento)
            m_aggiornamentoChiesto = false;
    }
}

void VistaImpostazioni::aggiorna()
{
    const bool configurato = m_sync.configurato();
    const bool autenticato = m_sync.autenticato();
    const bool cassa = m_postazione == Postazione::Cassa;
    m_accedi->setEnabled(cassa || (configurato && !autenticato));
    if (m_esci)
        m_esci->setEnabled(autenticato);
    m_sincronizza->setEnabled(configurato && autenticato);
    m_statoAccesso->setText(!configurato   ? (cassa ? QStringLiteral("Nessun server: la cassa lavora solo in locale.")
                                                    : QStringLiteral("Nessun server: si lavora sull'archivio locale."))
                            : autenticato ? (cassa ? QStringLiteral("Collegata come %1.").arg(m_imp.terminale)
                                                   : QStringLiteral("Collegato come %1.").arg(ClientServer::nomeAccount(m_imp.email)))
                                          : (cassa ? QStringLiteral("Questa cassa (%1) non è collegata: le vendite restano in coda. «Collega la cassa…» "
                                                                     "col nome di un amministratore.").arg(m_imp.terminale)
                                                   : QStringLiteral("Non collegato.")));

    // Marcatore del server (ISO con i microsecondi): all'italiana, ora locale
    const auto quando = Sincronizzatore::leggiMarcatore(m_archivio.ultimoSync());
    const QString ultimo = m_archivio.ultimoSync().isEmpty() ? QStringLiteral("mai")
                           : quando.isValid() ? quando.toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm"))
                                              : m_archivio.ultimoSync();
    m_info->setText(QStringLiteral("%1<br>Articoli in archivio: %2<br>Operazioni da inviare: %3 (rifiutate: %5)<br>"
                                   "Ultimo aggiornamento articoli: %4")
                        .arg(m_infoPostazione)
                        .arg(m_archivio.contaArticoli())
                        .arg(m_archivio.contaDaInviare())
                        .arg(ultimo)
                        .arg(m_archivio.contaDaVerificare()));
    if (cassa)
        aggiornaCassa(configurato, autenticato, ultimo);

    const auto reparti = m_archivio.reparti();
    m_reparti->setRowCount(reparti.size());
    for (int i = 0; i < reparti.size(); ++i) {
        const auto& r = reparti[i];
        m_reparti->setItem(i, 0, cella(QString::number(r.numero), true));
        m_reparti->setItem(i, 1, cella(r.descrizione));
        m_reparti->setItem(i, 2, cella(r.iva.natura.isEmpty() ? QStringLiteral("%1%").arg(r.iva.basisPoints / 100.0)
                                                              : r.iva.natura, true));
    }
}

} // namespace mdr
