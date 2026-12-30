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
    // Due schede: Generale (postazione, server, aggiornamenti, sincronizzazione) e Registratore
    // (collegamento, codici di pagamento e aliquote in tabella, reparti), per non stringere tutto.
    auto* principale = new QVBoxLayout(this);
    principale->setContentsMargins(0, 0, 0, 0);
    auto* schede = new QTabWidget(this);
    schede->setObjectName("impostazioni_schede");
    principale->addWidget(schede);
    auto* generale = new QWidget(schede);
    auto* colonne = new QHBoxLayout(generale);
    schede->addTab(generale, QStringLiteral("Generale"));
    // La colonna sinistra scorre: con tutti i gruppi è più alta dello schermo del POS (768 px) e,
    // senza scorrimento, imporrebbe la sua altezza a tutta la finestra, anche alla scheda Cassa.
    auto* scorrimento = new QScrollArea(this);
    scorrimento->setObjectName("impostazioni_scorrimento");
    scorrimento->setWidgetResizable(true);
    scorrimento->setFrameShape(QFrame::NoFrame);
    scorrimento->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScroller::grabGesture(scorrimento->viewport(), QScroller::TouchGesture);   // col dito sul POS
    auto* pannello = new QWidget(scorrimento);
    auto* sinistra = new QVBoxLayout(pannello);
    sinistra->setContentsMargins(0, 0, 0, 0);
    colonne->addWidget(scorrimento, 1);

    // Stile della gestione: si vede appena scelto
    if (m_postazione == Postazione::Gestione) {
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
    }

    // Postazione e server.
    auto* gruppoServer = new QGroupBox(QStringLiteral("Postazione e server"), this);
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
    auto* salva = new QPushButton(QStringLiteral("Salva"), gruppoServer);
    salva->setObjectName("salva_impostazioni");
    formServer->addRow(QStringLiteral("Server"), m_server);
    formServer->addRow(QStringLiteral("Chiave API"), m_apiKey);
    formServer->addRow(QString(), cerca);
    formServer->addRow(m_statoServer);
    sinistra->addWidget(gruppoServer);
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

    auto* rigaSalva = new QHBoxLayout;
    rigaSalva->addStretch();
    rigaSalva->addWidget(salva);
    sinistra->addLayout(rigaSalva);

    // Accesso operatore.
    const bool cassa = m_postazione == Postazione::Cassa;
    auto* gruppoAccesso = new QGroupBox(cassa ? QStringLiteral("Collegamento della cassa") : QStringLiteral("Accesso"), this);
    auto* formAccesso = new QFormLayout(gruppoAccesso);
    m_statoAccesso = new QLabel(gruppoAccesso);
    m_statoAccesso->setWordWrap(true);
    auto* bottoniAccesso = new QHBoxLayout;
    m_accedi = new QPushButton(cassa ? QStringLiteral("Collega la cassa…") : QStringLiteral("Vai all'accesso"), gruppoAccesso);
    m_accedi->setObjectName("vai_accesso");
    m_esci = new QPushButton(QStringLiteral("Esci"), gruppoAccesso);
    m_esci->setVisible(!cassa);   // la cassa resta collegata: si toglie dalla gestione (Elimina cassa)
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
    // A schermo intero sul POS touch non c'è la X della finestra.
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
    connect(&m_aggiornatore, &Aggiornatore::statoCambiato, this, &VistaImpostazioni::aggiornaStatoAggiornamenti);
    connect(&m_aggiornatore, &Aggiornatore::messaggio, this, &VistaImpostazioni::log);
    aggiornaStatoAggiornamenti();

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
    connect(rimetti, &QPushButton::clicked, this, [this] {
        const int n = m_archivio.rimettiInCoda();
        log(QStringLiteral("%1 operazioni rimesse in coda").arg(n));
        aggiorna();
        if (n > 0)
            m_sync.sincronizza();
    });
    layoutSync->addWidget(m_log, 1);
    destra->addWidget(gruppoSync, 2);

    schede->addTab(creaSchedaRegistratore(schede), QStringLiteral("Registratore"));

    connect(salva, &QPushButton::clicked, this, &VistaImpostazioni::salva);
    connect(m_accedi, &QPushButton::clicked, this, &VistaImpostazioni::accedi);
    connect(m_esci, &QPushButton::clicked, this, &VistaImpostazioni::esci);
    connect(m_sincronizza, &QPushButton::clicked, this, [this] {
        log(QStringLiteral("Sincronizzazione avviata"));
        m_sync.sincronizza();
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

QWidget* VistaImpostazioni::creaSchedaRegistratore(QWidget* parent)
{
    auto* scheda = new QWidget(parent);
    auto* colonne = new QHBoxLayout(scheda);
    auto* sinistra = new QVBoxLayout;
    auto* destra = new QVBoxLayout;
    colonne->addLayout(sinistra, 1);
    colonne->addLayout(destra, 1);

    // Collegamento, pagamenti e aliquote: solo la cassa emette scontrini. Una cassa di riserva
    // usa la rete, così può prendere il registratore di una cassa guasta senza spostare cavi.
    if (m_postazione == Postazione::Cassa) {
        auto* gruppoRt = new QGroupBox(QStringLiteral("Collegamento al registratore"), scheda);
        auto* formRt = new QFormLayout(gruppoRt);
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
        m_rtModalitaProva = new QCheckBox(QStringLiteral("Modalità prova: stampa documenti NON fiscali"), gruppoRt);
        m_rtModalitaProva->setObjectName("rt_modalita_prova");
        m_rtModalitaProva->setChecked(m_imp.rtProva);
        m_rtModalitaProva->setToolTip(QStringLiteral(
            "Per provare un registratore già in servizio: al posto dello scontrino stampa un documento "
            "gestionale non fiscale con le stesse righe. Le vendite NON vengono registrate né inviate al "
            "server; resi, annulli e chiusura Z sono bloccati. Vale dal riavvio della cassa."));
        auto* prova = new QPushButton(QStringLiteral("Prova collegamento"), gruppoRt);
        prova->setObjectName("rt_prova");
        m_rtProvaStampa = new QPushButton(QStringLiteral("Prova stampa"), gruppoRt);
        m_rtProvaStampa->setObjectName("rt_prova_stampa");
        m_rtProvaStampa->setToolTip(QStringLiteral("Stampa due righe NON fiscali: dice se il registratore "
                                                   "accetta le stampe dalla rete"));
        auto* bottoniRt = new QHBoxLayout;
        bottoniRt->addWidget(prova);
        bottoniRt->addWidget(m_rtProvaStampa);
        bottoniRt->addStretch();
        formRt->addRow(QStringLiteral("Collegamento"), m_rtConnessione);
        formRt->addRow(QStringLiteral("Porta USB"), m_rtPorta);
        formRt->addRow(QStringLiteral("Indirizzo IP"), m_rtIndirizzo);
        formRt->addRow(QStringLiteral("Utente"), m_rtUtente);
        formRt->addRow(QStringLiteral("Password"), m_rtPassword);
        formRt->addRow(QString(), m_rtModalitaProva);
        formRt->addRow(QString(), bottoniRt);
        connect(prova, &QPushButton::clicked, this, &VistaImpostazioni::provaRegistratore);
        connect(m_rtProvaStampa, &QPushButton::clicked, this, &VistaImpostazioni::provaStampa);
        sinistra->addWidget(gruppoRt);

        // Pagamenti: numero della riga nella tabella "(520) Modalità pagamento" del registratore.
        const auto conf = ConfigurazioneCustom::daTesto(m_imp.rtPagamenti, m_imp.rtAliquote);
        auto* gruppoPag = new QGroupBox(QStringLiteral("Pagamenti sul registratore"), scheda);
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
        sinistra->addWidget(gruppoPag, 1);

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
        auto* gruppoAliq = new QGroupBox(QStringLiteral("Aliquote IVA sul registratore"), scheda);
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
        destra->addWidget(gruppoAliq, 1);

        connect(m_rtConnessione, &QComboBox::currentIndexChanged, this, &VistaImpostazioni::aggiornaCampiRt);
        aggiornaCampiRt();
    }

    // Reparti come li conosce il gestionale (numero sul registratore e IVA).
    auto* gruppoReparti = new QGroupBox(QStringLiteral("Reparti"), scheda);
    auto* layoutReparti = new QVBoxLayout(gruppoReparti);
    m_reparti = new QTableWidget(0, 3, gruppoReparti);
    m_reparti->setObjectName("reparti_registratore");
    m_reparti->setHorizontalHeaderLabels({QStringLiteral("N."), QStringLiteral("Descrizione"), QStringLiteral("IVA")});
    m_reparti->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_reparti->verticalHeader()->setVisible(false);
    m_reparti->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layoutReparti->addWidget(m_reparti);
    destra->addWidget(gruppoReparti, 1);

    if (m_postazione == Postazione::Cassa) {
        auto* nota = new QLabel(QStringLiteral("Custom K3-F RT in rete, servizio XML attivo. Utente e password valgono "
                                               "appena salvati, il resto dal riavvio della cassa."),
                                scheda);
        nota->setWordWrap(true);
        auto* salva = new QPushButton(QStringLiteral("Salva"), scheda);
        salva->setObjectName("salva_registratore");
        connect(salva, &QPushButton::clicked, this, &VistaImpostazioni::salva);
        auto* riga = new QHBoxLayout;
        riga->addWidget(nota, 1);
        riga->addWidget(salva);
        sinistra->addLayout(riga);
    }
    return scheda;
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

void VistaImpostazioni::accedi()
{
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
    QString testo;
    switch (stato) {
    case S::Fermo:        testo = m_aggiornatore.ultimoMessaggio(); break;
    case S::Controllo:    testo = QStringLiteral("Controllo in corso…"); break;
    case S::Scaricamento: testo = QStringLiteral("Scaricamento… %1%").arg(m_aggiornatore.percentuale()); break;
    case S::Pronto:       testo = (pcDelServer()
                              ? QStringLiteral("<b>Versione %1 pronta</b>: «Aggiorna tutto» fa una copia dei dati e poi aggiorna "
                                               "server e programmi.")
                              : QStringLiteral("<b>Versione %1 pronta</b>: si installa da sola alla prossima accensione, quando "
                                               "il server è aggiornato, o subito con «Installa e riavvia».")).arg(m_aggiornatore.versionePronta());
                          break;
    case S::Errore:       testo = m_aggiornatore.ultimoMessaggio(); break;
    }
    m_statoAggiornamenti->setText(testo.isEmpty() ? QStringLiteral("Nessun controllo eseguito") : testo);
    m_controlla->setEnabled(stato != S::Controllo && stato != S::Scaricamento && m_aggiornatore.configurato());
    m_installa->setEnabled(stato == S::Pronto);
}

void VistaImpostazioni::aggiorna()
{
    const bool configurato = m_sync.configurato();
    const bool autenticato = m_sync.autenticato();
    const bool cassa = m_postazione == Postazione::Cassa;
    m_accedi->setEnabled(configurato && (cassa || !autenticato));
    m_esci->setEnabled(autenticato);
    m_sincronizza->setEnabled(configurato && autenticato);
    m_statoAccesso->setText(!configurato   ? (cassa ? QStringLiteral("Nessun server: la cassa lavora solo in locale.")
                                                    : QStringLiteral("Nessun server: si lavora sull'archivio locale."))
                            : autenticato ? (cassa ? QStringLiteral("Collegata come %1.").arg(m_imp.terminale)
                                                   : QStringLiteral("Collegato come %1.").arg(ClientServer::nomeAccount(m_imp.email)))
                                          : (cassa ? QStringLiteral("Questa cassa (%1) non è collegata: le vendite restano in coda. «Collega la cassa…» "
                                                                     "con nome e PIN di un amministratore.").arg(m_imp.terminale)
                                                   : QStringLiteral("Non collegato.")));

    m_info->setText(QStringLiteral("%1<br>Articoli in archivio: %2<br>Operazioni da inviare: %3 (rifiutate: %5)<br>"
                                   "Ultimo aggiornamento articoli: %4")
                        .arg(m_infoPostazione)
                        .arg(m_archivio.contaArticoli())
                        .arg(m_archivio.contaDaInviare())
                        .arg([this] {
                            // Marcatore del server (ISO con i microsecondi): all'italiana, ora locale
                            const auto quando = Sincronizzatore::leggiMarcatore(m_archivio.ultimoSync());
                            return m_archivio.ultimoSync().isEmpty() ? QStringLiteral("mai")
                                   : quando.isValid() ? quando.toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm"))
                                                      : m_archivio.ultimoSync();
                        }())
                        .arg(m_archivio.contaDaVerificare()));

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
