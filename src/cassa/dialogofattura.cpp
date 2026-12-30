#include "dialogofattura.h"

#include "core/codicefiscale.h"
#include "locale/clientserver.h"
#include "locale/sincronizzatore.h"
#include "comune.h"
#include "stile.h"

#include <QApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace mdr {

namespace {

struct Campo {
    const char* nome;
    const char* etichetta;
    int riga, colonna, larghezza;   // posto nella griglia a 4 colonne
};
const QList<Campo> campiNuovo = {
    {"ragione_sociale", "Ragione sociale (ditta)", 0, 0, 2}, {"cognome", "Cognome (privato)", 0, 2, 1},
    {"nome", "Nome (privato)", 0, 3, 1},                     {"partita_iva", "Partita IVA", 1, 0, 1},
    {"codice_fiscale", "Codice fiscale", 1, 1, 1},           {"indirizzo", "Indirizzo e numero", 1, 2, 2},
    {"cap", "CAP", 2, 0, 1},                                 {"comune", "Comune", 2, 1, 2},
    {"provincia", "Provincia", 2, 3, 1},                     {"codice_destinatario", "Codice SDI (facoltativo)", 3, 0, 1},
    {"pec", "PEC (facoltativa)", 3, 1, 3},
};

bool corrisponde(const QString& testo, const char* modello)
{
    return QRegularExpression(QLatin1String(modello)).match(testo).hasMatch();
}

QString testoErrore(const RispostaServer& r)
{
    if (r.stato == 0)
        return QStringLiteral("Il server non risponde: la fattura si può fare più tardi, lo scontrino resta valido.");
    return r.errore;
}

} // namespace

QString DialogoFattura::nomeCliente(const QJsonObject& c)
{
    const QString ditta = c.value("ragione_sociale").toString();
    return !ditta.isEmpty() ? ditta
                            : QStringLiteral("%1 %2").arg(c.value("cognome").toString(), c.value("nome").toString()).trimmed();
}

QStringList DialogoFattura::datiMancanti(const QJsonObject& c)
{
    auto vuoto = [&c](const char* campo) { return c.value(QLatin1String(campo)).toString().trimmed().isEmpty(); };
    QStringList m;
    if (vuoto("ragione_sociale") && (vuoto("cognome") || vuoto("nome")))
        m << QStringLiteral("ragione sociale oppure cognome e nome");
    if (vuoto("partita_iva") && vuoto("codice_fiscale"))
        m << QStringLiteral("partita IVA o codice fiscale");
    if (vuoto("indirizzo"))
        m << QStringLiteral("indirizzo");
    if (vuoto("comune"))
        m << QStringLiteral("comune");
    const QString nazione = c.value("nazione").toString();
    if ((nazione.isEmpty() || nazione == QLatin1String("IT")) && !corrisponde(c.value("cap").toString(), "^[0-9]{5}$"))
        m << QStringLiteral("CAP");
    return m;
}

QString DialogoFattura::controllaNuovo(const QJsonObject& c)
{
    if (const auto m = datiMancanti(c); !m.isEmpty())
        return QStringLiteral("Manca: %1.").arg(m.join(QStringLiteral(", ")));
    const QString piva = c.value("partita_iva").toString(), cf = c.value("codice_fiscale").toString();
    if (!piva.isEmpty() && (piva.size() != 11 || !codiceFiscaleValido(piva)))
        return QStringLiteral("La partita IVA non è giusta: ricontrollare le 11 cifre.");
    if (!cf.isEmpty() && !codiceFiscaleValido(cf))
        return QStringLiteral("Il codice fiscale non è giusto: ricontrollarlo.");
    if (!c.value("provincia").toString().isEmpty() && !corrisponde(c.value("provincia").toString(), "^[A-Z]{2}$"))
        return QStringLiteral("La provincia è di 2 lettere, es. NA.");
    const int sdi = int(c.value("codice_destinatario").toString().size());
    if (sdi != 0 && sdi != 6 && sdi != 7)
        return QStringLiteral("Il codice SDI ha 7 caratteri (6 per gli enti pubblici).");
    return {};
}

DialogoFattura::DialogoFattura(ArchivioLocale& archivio, Sincronizzatore& sync, const VenditaLocale& vendita, QWidget* parent)
    : QDialog(parent)
    , m_archivio(archivio)
    , m_sync(sync)
    , m_client(sync.client())
    , m_vendita(vendita)
    , m_id(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    setObjectName("fattura_finestra");
    setWindowTitle(QStringLiteral("Fattura"));
    resize(980, 690);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(6);
    auto* titolo = new QLabel(QStringLiteral("Fattura dello scontrino %1-%2 del %3   ·   € %4")
                                  .arg(vendita.azzeramento, 4, 10, QLatin1Char('0'))
                                  .arg(vendita.numero, 4, 10, QLatin1Char('0'))
                                  .arg(vendita.dataOra.toString(QStringLiteral("dd/MM/yyyy")), vendita.totale.toString()), this);
    titolo->setObjectName("fattura_titolo");
    titolo->setFont(fontGrande(font(), 15, true));
    layout->addWidget(titolo);

    auto tasto = [this](const char* nome, const QString& testo, QWidget* dove) {
        auto* b = new QPushButton(testo, dove);
        b->setObjectName(QLatin1String(nome));
        b->setMinimumHeight(48);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoDefault(false);
        b->setFont(fontGrande(font(), 12, true));
        return b;
    };

    m_pagine = new QStackedWidget(this);
    layout->addWidget(m_pagine, 1);

    // --- Pagina 1: cliente che c'è già ---
    auto* scelta = new QWidget(m_pagine);
    auto* ls = new QVBoxLayout(scelta);
    ls->setContentsMargins(0, 0, 0, 0);
    auto* riga = new QHBoxLayout;
    m_cerca = new QLineEdit(scelta);
    m_cerca->setObjectName("fattura_cerca");
    m_cerca->setPlaceholderText(QStringLiteral("Cerca il cliente: nome, partita IVA o codice fiscale"));
    m_cerca->setMinimumHeight(48);
    m_cerca->setFont(fontGrande(font(), 14));
    riga->addWidget(m_cerca, 1);
    auto* nuovo = tasto("fattura_nuovo", QStringLiteral("Cliente nuovo"), scelta);
    riga->addWidget(nuovo);
    ls->addLayout(riga);
    m_elenco = new QListWidget(scelta);
    m_elenco->setObjectName("fattura_clienti");
    m_elenco->setFont(fontGrande(font(), 12));
    m_elenco->setFocusPolicy(Qt::NoFocus);
    m_elenco->setMinimumHeight(120);
    ls->addWidget(m_elenco, 1);
    m_scelto = new QLabel(scelta);
    m_scelto->setObjectName("fattura_scelto");
    m_scelto->setWordWrap(true);
    m_scelto->setTextFormat(Qt::RichText);
    m_scelto->setFont(fontGrande(font(), 12));
    m_scelto->setMinimumHeight(44);
    ls->addWidget(m_scelto);
    m_pagine->addWidget(scelta);

    // --- Pagina 2: cliente nuovo ---
    auto* dati = new QWidget(m_pagine);
    auto* griglia = new QGridLayout(dati);
    griglia->setContentsMargins(0, 0, 0, 0);
    griglia->setVerticalSpacing(2);
    for (const auto& c : campiNuovo) {
        griglia->addWidget(new QLabel(QString::fromUtf8(c.etichetta), dati), c.riga * 2, c.colonna, 1, c.larghezza);
        auto* e = new QLineEdit(dati);
        e->setObjectName(QStringLiteral("fattura_%1").arg(QLatin1String(c.nome)));
        e->setMinimumHeight(38);
        e->setFont(fontGrande(font(), 12));
        griglia->addWidget(e, c.riga * 2 + 1, c.colonna, 1, c.larghezza);
        m_campi.insert(QLatin1String(c.nome), e);
    }
    m_campi["provincia"]->setMaxLength(2);
    m_campi["cap"]->setMaxLength(5);
    m_campi["codice_destinatario"]->setMaxLength(7);
    auto* fila = new QHBoxLayout;
    auto* indietro = tasto("fattura_indietro", QStringLiteral("Torna alla ricerca"), dati);
    m_salva = tasto("fattura_salva_cliente", QStringLiteral("Salva cliente"), dati);
    fila->addWidget(indietro);
    fila->addStretch();
    fila->addWidget(m_salva);
    griglia->addLayout(fila, 8, 0, 1, 4);
    griglia->setRowStretch(9, 1);
    m_pagine->addWidget(dati);

    m_messaggio = new QLabel(this);
    m_messaggio->setObjectName("fattura_messaggio");
    m_messaggio->setWordWrap(true);
    m_messaggio->setFont(fontGrande(font(), 12, true));
    m_messaggio->setMinimumHeight(40);
    layout->addWidget(m_messaggio);
    layout->addWidget(tastiera());

    auto* fondo = new QHBoxLayout;
    auto* chiudi = tasto("fattura_chiudi", QStringLiteral("Torna alla cassa"), this);
    m_emetti = tasto("fattura_emetti", QStringLiteral("Emetti fattura"), this);
    m_emetti->setEnabled(false);
    m_emetti->setStyleSheet(QStringLiteral("QPushButton:enabled { background: #2e7d32; color: white; }"));
    fondo->addWidget(chiudi, 1);
    fondo->addWidget(m_emetti, 2);
    layout->addLayout(fondo);

    m_ritardo = new QTimer(this);
    m_ritardo->setSingleShot(true);
    m_ritardo->setInterval(300);
    connect(m_cerca, &QLineEdit::textChanged, m_ritardo, qOverload<>(&QTimer::start));
    connect(m_ritardo, &QTimer::timeout, this, &DialogoFattura::cerca);
    connect(m_elenco, &QListWidget::itemClicked, this, [this](QListWidgetItem* voce) {
        if (const auto c = voce->data(Qt::UserRole).toJsonObject(); !c.isEmpty())
            scegli(c);
    });
    connect(nuovo, &QPushButton::clicked, this, [this] {
        m_pagine->setCurrentIndex(1);
        m_emetti->setEnabled(false);
        messaggio({});
        m_campi["ragione_sociale"]->setFocus();
    });
    connect(indietro, &QPushButton::clicked, this, [this] {
        m_pagine->setCurrentIndex(0);
        messaggio({});
        if (!m_cliente.isEmpty())
            scegli(m_cliente);
        m_cerca->setFocus();
    });
    connect(m_salva, &QPushButton::clicked, this, &DialogoFattura::salvaNuovo);
    connect(m_emetti, &QPushButton::clicked, this, &DialogoFattura::emetti);
    connect(chiudi, &QPushButton::clicked, this, &QDialog::reject);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* ora) {
        if (auto* e = qobject_cast<QLineEdit*>(ora); e && isAncestorOf(e))
            m_ultimoCampo = e;
    });
    m_ultimoCampo = m_cerca;
    m_cerca->setFocus();

    if (!m_client.configurato() || !m_client.autenticato())
        messaggio(QStringLiteral("La cassa non è collegata al server: le fatture si fanno solo col server acceso."), true);
    else
        cerca();
}

QWidget* DialogoFattura::tastiera()
{
    // Scrive nel campo toccato per ultimo: sul POS non c'è una tastiera vera
    auto* w = new QWidget(this);
    auto* g = new QGridLayout(w);
    g->setContentsMargins(0, 0, 0, 0);
    g->setSpacing(4);
    auto aggiungi = [&](const QString& nome, const QString& testo, int r, int c, int largo, std::function<void(QLineEdit*)> azione) {
        auto* b = new QPushButton(testo, w);
        b->setObjectName(QStringLiteral("fattura_tasto_") + nome);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoDefault(false);
        b->setMinimumSize(40, 42);
        b->setFont(fontGrande(font(), 12, true));
        connect(b, &QPushButton::clicked, this, [this, azione] { azione(m_ultimoCampo); });
        g->addWidget(b, r, c, 1, largo);
    };
    const QStringList righe = {QStringLiteral("1234567890"), QStringLiteral("QWERTYUIOP"), QStringLiteral("ASDFGHJKL'"),
                               QStringLiteral("ZXCVBNM.-@")};
    for (int r = 0; r < righe.size(); ++r)
        for (int c = 0; c < righe[r].size(); ++c) {
            const QString t = righe[r].mid(c, 1);
            aggiungi(t, t, r, c, 1, [t](QLineEdit* e) { e->insert(t); });
        }
    aggiungi(QStringLiteral("indietro"), QStringLiteral("←"), 0, 10, 2, [](QLineEdit* e) { e->backspace(); });
    aggiungi(QStringLiteral("cancella"), QStringLiteral("Cancella"), 1, 10, 2, [](QLineEdit* e) { e->clear(); });
    aggiungi(QStringLiteral("spazio"), QStringLiteral("Spazio"), 2, 10, 2, [](QLineEdit* e) { e->insert(QStringLiteral(" ")); });
    aggiungi(QStringLiteral("barra"), QStringLiteral("/"), 3, 10, 1, [](QLineEdit* e) { e->insert(QStringLiteral("/")); });
    aggiungi(QStringLiteral("virgola"), QStringLiteral(","), 3, 11, 1, [](QLineEdit* e) { e->insert(QStringLiteral(",")); });
    return w;
}

void DialogoFattura::messaggio(const QString& testo, bool errore)
{
    m_messaggio->setText(testo);
    m_messaggio->setStyleSheet(errore ? QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()) : QString());
}

void DialogoFattura::occupato(bool si)
{
    m_emetti->setEnabled(!si && !m_cliente.isEmpty() && datiMancanti(m_cliente).isEmpty());
    m_salva->setEnabled(!si);
    m_pagine->setEnabled(!si);
}

void DialogoFattura::cerca()
{
    QString risorsa = QStringLiteral("clienti?select=*&attivo=is.true&order=ragione_sociale.nullslast,cognome,nome&limit=60");
    const QString t = m_cerca->text().simplified();
    if (!t.isEmpty()) {
        QString v = t;
        v.replace(QLatin1Char('\\'), QString()).replace(QLatin1Char('"'), QString()).replace(QLatin1Char('*'), QString());
        v = QStringLiteral("\"*%1*\"").arg(v);
        QStringList parti;
        for (const auto* c : {"ragione_sociale", "cognome", "nome", "codice", "partita_iva", "codice_fiscale"})
            parti << QStringLiteral("%1.ilike.%2").arg(QLatin1String(c), v);
        risorsa += QStringLiteral("&or=") + ClientServer::valoreFiltro(QLatin1Char('(') + parti.join(QLatin1Char(',')) + QLatin1Char(')'));
    }
    const int questa = ++m_richiesta;
    QPointer<DialogoFattura> io(this);
    m_client.leggi(risorsa, [io, questa](const RispostaServer& r) {
        if (!io || questa != io->m_richiesta)
            return;
        io->m_elenco->clear();
        if (!r.ok()) {
            io->messaggio(testoErrore(r), true);
            return;
        }
        const auto clienti = r.json().array();
        for (const auto& v : clienti) {
            const auto c = v.toObject();
            const QString codice = c.value("partita_iva").toString().isEmpty() ? c.value("codice_fiscale").toString()
                                                                              : c.value("partita_iva").toString();
            QStringList parti{nomeCliente(c)};
            for (const auto& p : {codice, c.value("comune").toString()})
                if (!p.isEmpty())
                    parti << p;
            auto* voce = new QListWidgetItem(parti.join(QStringLiteral("   ·   ")), io->m_elenco);
            voce->setData(Qt::UserRole, c);
            voce->setSizeHint(QSize(0, 42));
        }
        if (clienti.isEmpty())
            new QListWidgetItem(QStringLiteral("Nessun cliente trovato: toccare «Cliente nuovo»"), io->m_elenco);
    });
}

void DialogoFattura::scegli(const QJsonObject& c)
{
    m_cliente = c;
    QStringList codici;
    if (!c.value("partita_iva").toString().isEmpty())
        codici << QStringLiteral("P. IVA %1").arg(c.value("partita_iva").toString());
    if (!c.value("codice_fiscale").toString().isEmpty())
        codici << QStringLiteral("C.F. %1").arg(c.value("codice_fiscale").toString());
    m_scelto->setText(QStringLiteral("<b>%1</b> &nbsp; %2<br>%3, %4 %5 %6")
                          .arg(nomeCliente(c).toHtmlEscaped(), codici.join(QStringLiteral(" · ")).toHtmlEscaped(),
                               c.value("indirizzo").toString().toHtmlEscaped(), c.value("cap").toString().toHtmlEscaped(),
                               c.value("comune").toString().toHtmlEscaped(), c.value("provincia").toString().toHtmlEscaped()));
    const auto mancano = datiMancanti(c);
    if (mancano.isEmpty())
        messaggio(QStringLiteral("Controllare i dati, poi «Emetti fattura»."));
    else
        messaggio(QStringLiteral("A questo cliente manca: %1. Si completa dalla Gestione, scheda Clienti.")
                      .arg(mancano.join(QStringLiteral(", "))), true);
    occupato(false);
}

void DialogoFattura::salvaNuovo()
{
    QJsonObject c{{"nazione", QStringLiteral("IT")}};
    for (auto it = m_campi.cbegin(); it != m_campi.cend(); ++it) {
        QString v = it.value()->text().simplified();
        if (it.key() == QLatin1String("partita_iva")) {
            v = normalizzaCodiceFiscale(v);
            if (v.startsWith(QLatin1String("IT")))
                v.remove(0, 2);
        } else if (it.key() == QLatin1String("codice_fiscale")) {
            v = normalizzaCodiceFiscale(v);
        } else if (it.key() == QLatin1String("provincia") || it.key() == QLatin1String("codice_destinatario")) {
            v = v.toUpper();
        } else if (it.key() == QLatin1String("pec")) {
            v = v.toLower();
        }
        if (!v.isEmpty())
            c.insert(it.key(), v);
    }
    if (const QString problema = controllaNuovo(c); !problema.isEmpty()) {
        messaggio(problema, true);
        return;
    }
    // C'è già? Si usa quello, senza farne un doppione
    const bool ditta = c.contains("partita_iva");
    const QString campo = ditta ? QStringLiteral("partita_iva") : QStringLiteral("codice_fiscale");
    occupato(true);
    messaggio(QStringLiteral("Salvataggio del cliente…"));
    QPointer<DialogoFattura> io(this);
    m_client.leggi(QStringLiteral("clienti?select=*&attivo=is.true&limit=1&%1=eq.%2").arg(campo, ClientServer::valoreFiltro(c.value(campo).toString())),
                   [io, c](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->occupato(false);
            io->messaggio(testoErrore(r), true);
            return;
        }
        if (const auto gia = r.json().array(); !gia.isEmpty()) {
            io->m_pagine->setCurrentIndex(0);
            io->scegli(gia.first().toObject());
            if (datiMancanti(io->m_cliente).isEmpty())
                io->messaggio(QStringLiteral("Questo cliente c'era già: controllare i dati, poi «Emetti fattura»."));
            return;
        }
        io->inserisciCliente(c);
    });
}

void DialogoFattura::inserisciCliente(const QJsonObject& c)
{
    QPointer<DialogoFattura> io(this);
    m_client.inserisci(QStringLiteral("clienti"), c, [io](const RispostaServer& r) {
        if (!io)
            return;
        const auto righe = r.json().array();
        if (!r.ok() || righe.isEmpty()) {
            io->occupato(false);
            io->m_emetti->setEnabled(false);
            io->messaggio(r.ok() ? QStringLiteral("Cliente non salvato.") : testoErrore(r), true);
            return;
        }
        io->m_pagine->setCurrentIndex(0);
        io->scegli(righe.first().toObject());
    });
}

void DialogoFattura::emetti()
{
    if (m_cliente.isEmpty() || !datiMancanti(m_cliente).isEmpty())
        return;
    occupato(true);
    // Il server deve avere lo scontrino: se è ancora in coda si manda adesso
    if (const auto v = m_archivio.vendita(m_vendita.id); v && !v->inviata) {
        messaggio(QStringLiteral("Invio dello scontrino al server…"));
        inviaScontrino();
        return;
    }
    creaFattura();
}

void DialogoFattura::inviaScontrino()
{
    connect(&m_sync, &Sincronizzatore::terminata, this, [this] {
        const auto v = m_archivio.vendita(m_vendita.id);
        if (v && v->inviata) {
            creaFattura();
            return;
        }
        occupato(false);
        messaggio(v && v->daVerificare
                      ? QStringLiteral("Il server ha rifiutato lo scontrino: %1").arg(v->erroreServer)
                      : QStringLiteral("Lo scontrino non è ancora arrivato al server: riprovare fra poco."), true);
    }, Qt::SingleShotConnection);
    if (!m_sync.inCorso())
        m_sync.sincronizza();
}

void DialogoFattura::creaFattura()
{
    messaggio(QStringLiteral("Creazione della fattura…"));
    const QJsonObject p{{"id", m_id}, {"cliente_id", m_cliente.value("id").toString()},
                        {"vendita_id", m_vendita.id.toString(QUuid::WithoutBraces)}};
    QPointer<DialogoFattura> io(this);
    m_client.rpc(QStringLiteral("emetti_fattura"), {{"p", p}}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->occupato(false);
            io->messaggio(testoErrore(r), true);
            return;
        }
        io->m_client.leggi(QStringLiteral("v_fatture?select=numero,anno&id=eq.") + io->m_id, [io](const RispostaServer& r) {
            if (!io)
                return;
            const auto f = r.json().array().first().toObject();
            io->m_numero = f.isEmpty() ? QStringLiteral("creata")
                                       : QStringLiteral("%1/%2").arg(f.value("numero").toInteger()).arg(f.value("anno").toInt());
            io->accept();
        });
    });
}

} // namespace mdr
