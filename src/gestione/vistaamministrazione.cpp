#include "vistaamministrazione.h"

#include "comune.h"

#include "dialogoimportazione.h"

#include "tabellaserver.h"
#include "tastierino.h"
#include "stile.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace mdr {

namespace {

// Risposta di una scrittura con "return=representation": vuota = negata da RLS.
bool scritturaRiuscita(QWidget* parent, const QString& titolo, const RispostaServer& r)
{
    if (r.ok() && !r.json().array().isEmpty())
        return true;
    mostraErroreServer(parent, titolo, r.ok() ? RispostaServer{403, {}, QStringLiteral("Permesso negato")} : r);
    return false;
}

// Nell'ordine in cui si creano di solito; il valore è quello del database (ruolo_operatore).
QComboBox* sceltaRuolo(const QString& attuale, QWidget* parent)
{
    auto* c = new QComboBox(parent);
    c->setObjectName("utente_ruolo");
    c->addItem(QStringLiteral("Cassiere: solo la cassa"), QStringLiteral("cassiere"));
    c->addItem(QStringLiteral("Magazziniere: articoli, magazzino, palmare"), QStringLiteral("magazziniere"));
    c->addItem(QStringLiteral("Responsabile: tutto, tranne utenti e casse"), QStringLiteral("responsabile"));
    c->addItem(QStringLiteral("Amministratore: tutto"), QStringLiteral("amministratore"));
    c->setCurrentIndex(std::max(0, c->findData(attuale)));
    return c;
}

QLineEdit* campoPin(const QString& nome, QWidget* parent)
{
    auto* e = new QLineEdit(parent);
    e->setObjectName(nome);
    e->setEchoMode(QLineEdit::Password);
    e->setMaxLength(8);
    e->setPlaceholderText(QStringLiteral("da 4 a 8 cifre"));
    e->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,8}")), e));
    return e;
}

// Salva/Annulla in fondo al modulo; "controlla" dice cosa non va (vuoto = si salva) e la finestra
// resta aperta con quello che si era scritto.
void chiudiModulo(QDialog* d, QFormLayout* form, std::function<QString()> controlla)
{
    auto* errore = new QLabel(d);
    errore->setObjectName("dialogo_errore");
    errore->setWordWrap(true);
    errore->setStyleSheet(QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));
    errore->hide();
    form->addRow(errore);
    auto* bottoni = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, d);
    bottoni->button(QDialogButtonBox::Save)->setText(QStringLiteral("Salva"));
    bottoni->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Annulla"));
    form->addRow(bottoni);
    QObject::connect(bottoni, &QDialogButtonBox::accepted, d, [d, errore, controlla = std::move(controlla)] {
        const QString testo = controlla();
        errore->setText(testo);
        errore->setVisible(!testo.isEmpty());
        if (testo.isEmpty())
            d->accept();
    });
    QObject::connect(bottoni, &QDialogButtonBox::rejected, d, &QDialog::reject);
}

QString controllaPin(const QLineEdit* pin, const QLineEdit* ancora)
{
    if (pin->text().size() < 4)
        return QStringLiteral("Il PIN deve avere da 4 a 8 cifre.");
    return pin->text() == ancora->text() ? QString() : QStringLiteral("I due PIN non sono uguali.");
}

QString maiuscola(QString testo)
{
    if (!testo.isEmpty())
        testo[0] = testo[0].toUpper();
    return testo;
}

// Dialogo semplice: un campo di testo per colonna.
class DialogoCampi : public QDialog {
public:
    DialogoCampi(const QString& titolo, const QList<QPair<QString, QString>>& campi, const QJsonObject& valori,
                 QWidget* parent)
        : QDialog(parent)
        , m_definizione(campi)
    {
        setWindowTitle(titolo);
        setMinimumWidth(480);
        auto* form = new QFormLayout(this);
        for (const auto& [campo, etichetta] : campi) {
            auto* e = new QLineEdit(valori.value(campo).toVariant().toString(), this);
            m_campi.insert(campo, e);
            form->addRow(etichetta, e);
        }
        m_attivo = new QCheckBox(QStringLiteral("Attivo"), this);
        m_attivo->setChecked(valori.isEmpty() || valori.value("attivo").toBool());
        form->addRow(QString(), m_attivo);
        auto* bottoni = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        form->addRow(bottoni);
        connect(bottoni, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(bottoni, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    QJsonObject valori() const
    {
        QJsonObject o;
        for (const auto& [campo, etichetta] : m_definizione) {
            const auto t = m_campi.value(campo)->text().trimmed();
            o.insert(campo, t.isEmpty() ? QJsonValue() : QJsonValue(t));
        }
        o.insert("attivo", m_attivo->isChecked());
        return o;
    }

private:
    QList<QPair<QString, QString>> m_definizione;
    QMap<QString, QLineEdit*> m_campi;
    QCheckBox* m_attivo;
};

const QList<QPair<QString, QString>> campiFornitore = {
    {"codice", "Codice"}, {"ragione_sociale", "Ragione sociale"}, {"partita_iva", "Partita IVA"},
    {"codice_fiscale", "Codice fiscale"}, {"indirizzo", "Indirizzo"}, {"cap", "CAP"}, {"comune", "Comune"},
    {"provincia", "Provincia"}, {"telefono", "Telefono"}, {"email", "Email"}, {"pec", "PEC"}, {"iban", "IBAN"},
    {"giorni_ordine", "Si ordina ogni (giorni)"}, {"note", "Note"},
};

} // namespace

// ---------------------------------------------------------------- Fornitori

VistaFornitori::VistaFornitori(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    auto* barra = new QHBoxLayout;
    m_cerca = new QLineEdit(this);
    m_cerca->setPlaceholderText(QStringLiteral("Cerca per nome, codice o partita IVA"));
    m_cerca->setClearButtonEnabled(true);
    barra->addWidget(m_cerca, 1);
    auto* nuovo = new QPushButton(QStringLiteral("Nuovo fornitore"), this);
    auto* modifica = new QPushButton(QStringLiteral("Modifica"), this);
    auto* importa = new QPushButton(QStringLiteral("Importa da file…"), this);
    importa->setObjectName("importa_fornitori");
    barra->addWidget(nuovo);
    barra->addWidget(modifica);
    barra->addWidget(importa);
    barra->addWidget(pulsanteEsporta(this, QStringLiteral("fornitori"), [this] {
        return QList<FoglioXlsx>{m_tabella->foglio(QStringLiteral("Fornitori"))};
    }));
    layout->addLayout(barra);
    connect(importa, &QPushButton::clicked, this, [this] {
        importaDaFile(m_client, TipoImportazione::Fornitori, this, [this] { aggiorna(); });
    });
    m_tabella = new TabellaServer({
        {"codice", QStringLiteral("Codice")},
        {"ragione_sociale", QStringLiteral("Ragione sociale")},
        {"partita_iva", QStringLiteral("Partita IVA")},
        {"comune", QStringLiteral("Comune")},
        {"telefono", QStringLiteral("Telefono")},
        {"email", QStringLiteral("Email")},
        {"giorni_ordine", QStringLiteral("Ordina ogni"), ColonnaServer::Testo,
         [](const QJsonObject& f) {
             return f.value("giorni_ordine").isNull() ? QString() : QStringLiteral("%1 giorni").arg(f.value("giorni_ordine").toInt());
         }},
        {"attivo", QStringLiteral("Attivo"), ColonnaServer::SiNo},
    }, this);
    m_tabella->setObjectName("fornitori");
    m_tabella->testoVuoto = QStringLiteral("Nessun fornitore");
    layout->addWidget(m_tabella, 1);

    auto* ritardo = new QTimer(this);
    ritardo->setObjectName("ritardo");
    ritardo->setSingleShot(true);
    ritardo->setInterval(400);
    connect(m_cerca, &QLineEdit::textChanged, ritardo, qOverload<>(&QTimer::start));
    connect(ritardo, &QTimer::timeout, this, &VistaFornitori::aggiorna);
    connect(nuovo, &QPushButton::clicked, this, [this] { this->modifica({}); });
    connect(modifica, &QPushButton::clicked, this, [this] {
        if (const auto f = m_tabella->selezionata())
            this->modifica(*f);
    });
    connect(m_tabella, &TabellaServer::attivata, this, &VistaFornitori::modifica);
}

void VistaFornitori::trova(const QString& testo, const QString& campo, const QString& valore)
{
    m_cerca->setText(testo);
    findChild<QTimer*>("ritardo")->stop();   // aggiorna() la chiama chi apre la scheda
    m_tabella->scegliAllArrivo(campo, valore);
}

void VistaFornitori::aggiorna()
{
    QString risorsa = QStringLiteral("fornitori?select=*&order=ragione_sociale&limit=500");
    const QString t = m_cerca->text().trimmed();
    if (!t.isEmpty()) {
        QString v = QLatin1Char('*') + t + QLatin1Char('*');
        v.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        v = QLatin1Char('"') + v + QLatin1Char('"');
        risorsa += QStringLiteral("&or=") + ClientServer::valoreFiltro(
            QStringLiteral("(ragione_sociale.ilike.%1,codice.ilike.%1,partita_iva.ilike.%1)").arg(v));
    }
    m_tabella->carica(m_client, risorsa);
}

void VistaFornitori::modifica(const QJsonObject& fornitore)
{
    DialogoCampi d(fornitore.isEmpty() ? QStringLiteral("Nuovo fornitore") : QStringLiteral("Modifica fornitore"),
                   campiFornitore, fornitore, this);
    if (d.exec() != QDialog::Accepted)
        return;
    QJsonObject v = d.valori();
    if (v.value("ragione_sociale").toString().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Fornitori"), QStringLiteral("La ragione sociale è obbligatoria."));
        return;
    }
    // Partita IVA senza "IT" davanti: le fatture passive si abbinano su questa.
    v.insert("partita_iva", v.value("partita_iva").toString().toUpper().remove(QRegularExpression(QStringLiteral("^IT|\\s"))));
    if (v.value("partita_iva").toString().isEmpty())
        v.insert("partita_iva", QJsonValue());
    // Giorni da coprire nella proposta d'ordine: numero intero da 1 a 120, vuoto = 14
    if (const QString g = v.value("giorni_ordine").toString(); !g.isEmpty()) {
        bool ok = false;
        const int giorni = g.toInt(&ok);
        if (!ok || giorni < 1 || giorni > 120) {
            QMessageBox::warning(this, QStringLiteral("Fornitori"), QStringLiteral("«Si ordina ogni» va da 1 a 120 giorni (vuoto = 14)."));
            return;
        }
        v.insert("giorni_ordine", giorni);
    }
    QPointer<VistaFornitori> io(this);
    auto dopo = [io](const RispostaServer& r) {
        if (io && scritturaRiuscita(io, QStringLiteral("Fornitori"), r))
            io->aggiorna();
    };
    if (fornitore.isEmpty())
        m_client.inserisci(QStringLiteral("fornitori"), v, dopo);
    else
        m_client.modifica(QStringLiteral("fornitori"), QStringLiteral("id=eq.") + fornitore.value("id").toString(), v, dopo);
}

// ---------------------------------------------------------------- Operatori

VistaOperatori::VistaOperatori(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(titoloSezione(QStringLiteral("Utenti"),
                                    QStringLiteral("Lo stesso nome e lo stesso PIN valgono in gestione, in cassa e sul palmare."), this));
    auto* barra = new QHBoxLayout;
    auto* nuovo = new QPushButton(style()->standardIcon(QStyle::SP_FileIcon), QStringLiteral("Nuovo utente…"), this);
    nuovo->setObjectName("nuovo_utente");
    auto* modifica = new QPushButton(QStringLiteral("Modifica…"), this);
    modifica->setObjectName("modifica_utente");
    auto* pin = new QPushButton(QStringLiteral("Cambia PIN…"), this);
    pin->setObjectName("cambia_pin");
    auto* elimina = new QPushButton(style()->standardIcon(QStyle::SP_TrashIcon), QStringLiteral("Elimina"), this);
    elimina->setObjectName("elimina_utente");
    auto* aggiorna = pulsanteAggiorna(this);
    for (auto* b : {nuovo, modifica, pin, elimina})
        barra->addWidget(b);
    barra->addStretch();
    barra->addWidget(aggiorna);
    layout->addLayout(barra);
    m_tabella = new TabellaServer({
        {"nome", QStringLiteral("Nome")},
        {"ruolo", QStringLiteral("Ruolo"), ColonnaServer::Testo,
         [](const QJsonObject& o) {
             return maiuscola(o.value("ruolo").toString())
                 + (o.value("attivo").toBool() ? QString() : QStringLiteral(" (disattivato)"));
         }},
        {"pin", QStringLiteral("PIN"), ColonnaServer::Testo,
         [](const QJsonObject& o) {
             return valoreCampo(o, "operatori_pin.updated_at").isNull() ? QStringLiteral("manca: «Cambia PIN…»") : QStringLiteral("impostato");
         }},
    }, this);
    m_tabella->setObjectName("operatori");
    m_tabella->testoVuoto = QStringLiteral("Nessun utente: «Nuovo utente…» per crearne uno");
    m_tabella->evidenzia = [](const QJsonObject& o) {
        return !o.value("attivo").toBool() || valoreCampo(o, "operatori_pin.updated_at").isNull();
    };
    layout->addWidget(m_tabella, 2);

    layout->addWidget(titoloSezione(QStringLiteral("Casse"), QStringLiteral("I PC che possono vendere."), this));
    auto* barraCasse = new QHBoxLayout;
    auto* eliminaCassa = new QPushButton(style()->standardIcon(QStyle::SP_TrashIcon), QStringLiteral("Elimina cassa"), this);
    eliminaCassa->setObjectName("elimina_cassa");
    barraCasse->addWidget(eliminaCassa);
    barraCasse->addWidget(nota(QStringLiteral("Per aggiungerne una: aprire il programma della cassa sul suo PC e scrivere nome e PIN "
                                              "di un amministratore."),
                               this), 1);
    layout->addLayout(barraCasse);
    m_casse = new TabellaServer({
        {"id", QStringLiteral("Cassa")},
        {"descrizione", QStringLiteral("Descrizione")},
        {"collegata", QStringLiteral("Collegata a un PC"), ColonnaServer::SiNo},
        {"ultimo_contatto", QStringLiteral("Ultimo collegamento"), ColonnaServer::DataOra},
    }, this);
    m_casse->setObjectName("casse");
    m_casse->testoVuoto = QStringLiteral("Nessuna cassa: si aggiunge dal suo PC");
    layout->addWidget(m_casse, 1);

    connect(modifica, &QPushButton::clicked, this, [this] {
        if (const auto o = scelta(m_tabella, QStringLiteral("Modifica"), QStringLiteral("l'utente")))
            this->modifica(*o);
    });
    connect(m_tabella, &TabellaServer::attivata, this, &VistaOperatori::modifica);
    connect(pin, &QPushButton::clicked, this, &VistaOperatori::impostaPin);
    connect(nuovo, &QPushButton::clicked, this, &VistaOperatori::nuovoUtente);
    connect(elimina, &QPushButton::clicked, this, &VistaOperatori::eliminaUtente);
    connect(eliminaCassa, &QPushButton::clicked, this, &VistaOperatori::eliminaCassa);
    connect(aggiorna, &QPushButton::clicked, this, &VistaOperatori::aggiorna);
}

void VistaOperatori::aggiorna()
{
    m_tabella->carica(m_client, QStringLiteral("operatori?select=id,nome,ruolo,attivo,operatori_pin(updated_at)&eliminato=is.false&order=nome"),
                      [this](const QJsonArray& righe) {
        QStringList nomi;
        for (const auto& r : righe) {
            const auto o = r.toObject();
            if (o.value("attivo").toBool() && o.value("ruolo").toString() != QLatin1String("cassiere")
                && !valoreCampo(o, "operatori_pin.updated_at").isNull())
                nomi << o.value("nome").toString();
        }
        emit utentiGestione(nomi);
    });
    QPointer<VistaOperatori> io(this);
    m_client.rpc(QStringLiteral("casse_con_account"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (r.ok())
            io->m_casse->mostra(r.json().array());
        else
            io->m_casse->mostraErrore(r.errore);
    });
}

std::optional<QJsonObject> VistaOperatori::scelta(TabellaServer* tabella, const QString& titolo, const QString& cosa)
{
    const auto riga = tabella->selezionata();
    if (!riga)
        QMessageBox::information(this, titolo, QStringLiteral("Scegliere prima %1 nell'elenco.").arg(cosa));
    return riga;
}

void VistaOperatori::chiama(const QString& funzione, const QJsonObject& parametri, const QString& titolo)
{
    QPointer<VistaOperatori> io(this);
    m_client.rpc(funzione, parametri, [io, titolo](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok())
            mostraErroreServer(io, titolo, r);
        io->aggiorna();
    });
}

void VistaOperatori::nuovoUtente()
{
    QDialog d(this);
    d.setObjectName("dialogo_nuovo_utente");
    d.setWindowTitle(QStringLiteral("Nuovo utente"));
    d.setMinimumWidth(440);
    auto* form = new QFormLayout(&d);
    auto* nome = new QLineEdit(&d);
    nome->setObjectName("utente_nome");
    nome->setPlaceholderText(QStringLiteral("es. Mario"));
    auto* pin = campoPin(QStringLiteral("utente_pin"), &d);
    auto* ancora = campoPin(QStringLiteral("utente_pin_ancora"), &d);
    auto* ruolo = sceltaRuolo(QStringLiteral("cassiere"), &d);
    form->addRow(QStringLiteral("Nome"), nome);
    form->addRow(QStringLiteral("PIN"), pin);
    form->addRow(QStringLiteral("Ripetere il PIN"), ancora);
    form->addRow(QStringLiteral("Ruolo"), ruolo);
    form->addRow(new Tastierino({pin, ancora}, &d, 44));
    chiudiModulo(&d, form, [=] { return nome->text().trimmed().isEmpty() ? QStringLiteral("Manca il nome.") : controllaPin(pin, ancora); });
    if (d.exec() != QDialog::Accepted)
        return;
    chiama(QStringLiteral("crea_utente"),
           {{"p", QJsonObject{{"nome", nome->text().trimmed()}, {"pin", pin->text()}, {"ruolo", ruolo->currentData().toString()}}}},
           QStringLiteral("Nuovo utente"));
}

void VistaOperatori::modifica(const QJsonObject& operatore)
{
    QDialog d(this);
    d.setObjectName("dialogo_modifica_utente");
    d.setWindowTitle(QStringLiteral("Modifica utente"));
    d.setMinimumWidth(440);
    auto* form = new QFormLayout(&d);
    auto* nome = new QLineEdit(operatore.value("nome").toString(), &d);
    nome->setObjectName("utente_nome");
    auto* ruolo = sceltaRuolo(operatore.value("ruolo").toString(), &d);
    form->addRow(QStringLiteral("Nome"), nome);
    form->addRow(QStringLiteral("Ruolo"), ruolo);
    // Solo per chi era stato disattivato con le versioni di prima: adesso si elimina
    QCheckBox* riattiva = nullptr;
    if (!operatore.value("attivo").toBool()) {
        riattiva = new QCheckBox(QStringLiteral("Riattiva: può di nuovo entrare"), &d);
        form->addRow(QString(), riattiva);
    }
    chiudiModulo(&d, form, [=] { return nome->text().trimmed().isEmpty() ? QStringLiteral("Manca il nome.") : QString(); });
    if (d.exec() != QDialog::Accepted)
        return;
    QJsonObject p{{"id", operatore.value("id")}, {"nome", nome->text().trimmed()}, {"ruolo", ruolo->currentData().toString()}};
    if (riattiva && riattiva->isChecked())
        p.insert("attivo", true);
    chiama(QStringLiteral("modifica_utente"), {{"p", p}}, QStringLiteral("Modifica utente"));
}

void VistaOperatori::impostaPin()
{
    const auto o = scelta(m_tabella, QStringLiteral("Cambia PIN"), QStringLiteral("l'utente"));
    if (!o)
        return;
    QDialog d(this);
    d.setObjectName("dialogo_pin");
    d.setWindowTitle(QStringLiteral("PIN di %1").arg(o->value("nome").toString()));
    d.setMinimumWidth(380);
    auto* form = new QFormLayout(&d);
    auto* pin = campoPin(QStringLiteral("utente_pin"), &d);
    auto* ancora = campoPin(QStringLiteral("utente_pin_ancora"), &d);
    form->addRow(QStringLiteral("PIN nuovo"), pin);
    form->addRow(QStringLiteral("Ripetere il PIN"), ancora);
    form->addRow(new Tastierino({pin, ancora}, &d, 44));
    chiudiModulo(&d, form, [=] { return controllaPin(pin, ancora); });
    if (d.exec() != QDialog::Accepted)
        return;
    chiama(QStringLiteral("imposta_pin"), {{"p_operatore_id", o->value("id").toString()}, {"p_pin", pin->text()}},
           QStringLiteral("Cambia PIN"));
}

namespace {

bool confermaElimina(QWidget* parent, const QString& titolo, const QString& testo)
{
    QMessageBox m(QMessageBox::Warning, titolo, testo, QMessageBox::NoButton, parent);
    m.setObjectName("conferma_elimina");
    auto* si = m.addButton(QStringLiteral("Elimina"), QMessageBox::AcceptRole);
    si->setObjectName("conferma_si");
    m.setDefaultButton(m.addButton(QStringLiteral("Annulla"), QMessageBox::RejectRole));
    m.exec();
    return m.clickedButton() == si;
}

} // namespace

void VistaOperatori::eliminaUtente()
{
    const auto o = scelta(m_tabella, QStringLiteral("Elimina"), QStringLiteral("l'utente"));
    if (o && confermaElimina(this, QStringLiteral("Elimina utente"),
                             QStringLiteral("Eliminare %1?\n\nNon potrà più entrare in gestione, in cassa e sul palmare. Le vendite già "
                                            "fatte restano, col suo nome.").arg(o->value("nome").toString())))
        chiama(QStringLiteral("elimina_utente"), {{"p_id", o->value("id").toString()}}, QStringLiteral("Elimina utente"));
}

void VistaOperatori::eliminaCassa()
{
    const auto c = scelta(m_casse, QStringLiteral("Elimina cassa"), QStringLiteral("la cassa"));
    if (!c)
        return;
    QString testo = QStringLiteral("Eliminare %1?\n\nLe vendite già arrivate al server restano.").arg(c->value("id").toString());
    if (c->value("collegata").toBool()) {
        const auto ultimo = QDateTime::fromString(c->value("ultimo_contatto").toString(), Qt::ISODate).toLocalTime();
        testo += QStringLiteral(" Il suo PC non potrà più mandare niente: le vendite che non ha ancora inviato resterebbero solo lì.")
               + (ultimo.isValid() ? QStringLiteral("\n\nUltimo collegamento: %1.").arg(ultimo.toString(QStringLiteral("dd/MM/yyyy HH:mm")))
                                   : QString());
    }
    if (confermaElimina(this, QStringLiteral("Elimina cassa"), testo))
        chiama(QStringLiteral("elimina_cassa"), {{"p_codice", c->value("id").toString()}}, QStringLiteral("Elimina cassa"));
}

// ---------------------------------------------------------------- Negozio

VistaNegozio::VistaNegozio(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    auto* gruppo = new QGroupBox(QStringLiteral("Dati del negozio per le fatture elettroniche"), this);
    auto* form = new QFormLayout(gruppo);
    const QList<QPair<QString, QString>> campi = {
        {"ragione_sociale", "Ragione sociale"}, {"partita_iva", "Partita IVA"}, {"codice_fiscale", "Codice fiscale"},
        {"indirizzo", "Indirizzo"}, {"cap", "CAP"}, {"comune", "Comune"}, {"provincia", "Provincia"},
        {"nazione", "Nazione"}, {"regime_fiscale", "Regime fiscale"}, {"telefono", "Telefono"}, {"email", "Email"},
        {"pec", "PEC"}, {"iban", "IBAN"},
    };
    for (const auto& [campo, etichetta] : campi) {
        auto* e = new QLineEdit(gruppo);
        m_campi.insert(campo, e);
        form->addRow(etichetta, e);
    }
    m_campi["regime_fiscale"]->setToolTip(QStringLiteral("RF01 ordinario, RF19 forfettario…"));
    m_bollo = new QCheckBox(QStringLiteral("Addebitare al cliente il bollo da 2 € sulle fatture esenti oltre 77,47 €"), gruppo);
    form->addRow(QString(), m_bollo);
    layout->addWidget(gruppo);
    auto* barra = new QHBoxLayout;
    m_stato = new QLabel(this);
    barra->addWidget(m_stato, 1);
    m_salva = new QPushButton(QStringLiteral("Salva"), this);
    barra->addWidget(m_salva);
    layout->addLayout(barra);
    layout->addStretch();
    connect(m_salva, &QPushButton::clicked, this, &VistaNegozio::salva);
}

void VistaNegozio::aggiorna()
{
    m_stato->setText(QStringLiteral("Caricamento…"));
    QPointer<VistaNegozio> io(this);
    m_client.leggi(QStringLiteral("impostazioni?select=*"), [io](const RispostaServer& r) {
        if (!io)
            return;
        const auto righe = r.json().array();
        if (!r.ok() || righe.isEmpty()) {
            io->m_stato->setText(QStringLiteral("Errore: %1").arg(r.errore));
            return;
        }
        const auto o = righe.first().toObject();
        for (auto it = io->m_campi.begin(); it != io->m_campi.end(); ++it)
            it.value()->setText(o.value(it.key()).toString());
        io->m_bollo->setChecked(o.value("addebita_bollo").toBool());
        io->m_stato->setText(QString());
    });
}

void VistaNegozio::salva()
{
    QJsonObject v;
    for (auto it = m_campi.cbegin(); it != m_campi.cend(); ++it) {
        const auto t = it.value()->text().trimmed();
        v.insert(it.key(), t.isEmpty() ? QJsonValue() : QJsonValue(t));
    }
    // Colonne obbligatorie sul server.
    v.insert("ragione_sociale", m_campi["ragione_sociale"]->text().trimmed());
    if (v.value("nazione").isNull())
        v.insert("nazione", QStringLiteral("IT"));
    if (v.value("regime_fiscale").isNull())
        v.insert("regime_fiscale", QStringLiteral("RF01"));
    v.insert("addebita_bollo", m_bollo->isChecked());
    m_salva->setEnabled(false);
    QPointer<VistaNegozio> io(this);
    m_client.modifica(QStringLiteral("impostazioni"), QStringLiteral("id=eq.true"), v, [io](const RispostaServer& r) {
        if (!io)
            return;
        io->m_salva->setEnabled(true);
        if (scritturaRiuscita(io, QStringLiteral("Negozio"), r))
            io->m_stato->setText(QStringLiteral("Salvato."));
    });
}

} // namespace mdr
