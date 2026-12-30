#include "collegamentocassa.h"

#include "comune.h"
#include "locale/clientserver.h"
#include "tastierino.h"
#include "stile.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLineEdit>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace mdr {

CollegamentoCassa::CollegamentoCassa(QObject* parent)
    : QObject(parent)
    , m_amministratore(new ClientServer(this))
    , m_cassa(new ClientServer(this))
{
    connect(m_amministratore, &ClientServer::accessoFallito, this, &CollegamentoCassa::fallito);
    connect(m_amministratore, &ClientServer::accessoRiuscito, this, [this] {
        m_amministratore->rpc(QStringLiteral("ruolo_corrente"), {}, [this](const RispostaServer& r) {
            if (!r.ok())
                return fallito(r.errore);
            if (QString::fromUtf8(r.corpo).trimmed() != QLatin1String("\"amministratore\"")) {
                m_amministratore->esci();
                return fallito(QStringLiteral("Per collegare una cassa serve un amministratore"));
            }
            m_amministratore->rpc(QStringLiteral("casse_con_account"), {}, [this](const RispostaServer& casse) {
                if (!casse.ok())
                    return fallito(casse.errore);
                m_elenco = casse.json().array();
                m_entrato = true;
                m_inCorso = false;
                emit entrato();
            });
        });
    });
    connect(m_cassa, &ClientServer::accessoFallito, this, &CollegamentoCassa::fallito);
    connect(m_cassa, &ClientServer::accessoRiuscito, this, [this](const QString& account) {
        m_inCorso = false;
        emit collegata(m_codice, account, m_cassa->refreshToken());
    });
}

void CollegamentoCassa::configura(const QUrl& server, const QString& apiKey)
{
    if (server == m_server && apiKey == m_apiKey)
        return;
    m_server = server;
    m_apiKey = apiKey;
    m_entrato = false;
    m_elenco = {};
    for (auto* c : {m_amministratore, m_cassa}) {
        c->esci();
        c->configura(server, apiKey);
    }
}

void CollegamentoCassa::fallito(const QString& testo)
{
    m_inCorso = false;
    emit errore(testo);
}

void CollegamentoCassa::entra(const QString& nome, const QString& pin)
{
    if (m_inCorso)
        return;
    m_inCorso = true;
    m_entrato = false;
    m_amministratore->accediConPin(nome, pin);
}

QStringList CollegamentoCassa::casse() const
{
    QStringList out;
    for (const auto& c : m_elenco)
        out << c.toObject().value("id").toString();
    return out;
}

bool CollegamentoCassa::giaCollegata(const QString& codice) const
{
    for (const auto& c : m_elenco)
        if (c.toObject().value("id").toString() == codice)
            return c.toObject().value("collegata").toBool();
    return false;
}

QString CollegamentoCassa::prossimaCassa(const QStringList& esistenti)
{
    for (int n = 1;; ++n) {
        const QString c = QStringLiteral("CASSA%1").arg(n);
        if (!esistenti.contains(c, Qt::CaseInsensitive))
            return c;
    }
}

QString CollegamentoCassa::proposta() const
{
    // Solo le CASSA...: tra i terminali c'è anche il PC dell'ufficio
    for (const auto& codice : casse())
        if (codice.startsWith(QLatin1String("CASSA")) && !giaCollegata(codice))
            return codice;
    return prossimaCassa(casse());
}

bool CollegamentoCassa::codiceValido(const QString& codice)
{
    static const QRegularExpression valido(QStringLiteral("^[A-Z0-9_-]{1,20}$"));
    return valido.match(codice).hasMatch();
}

void CollegamentoCassa::collega(const QString& codice, bool sostituisci)
{
    if (m_inCorso)
        return;
    m_inCorso = true;
    m_codice = codice;
    m_amministratore->rpc(QStringLiteral("collega_cassa"),
                          {{"p", QJsonObject{{"codice", codice}, {"sostituisci", sostituisci}}}},
                          [this](const RispostaServer& r) {
        if (r.codice == QLatin1String("MDRC1")) {
            m_inCorso = false;
            emit daSostituire(m_codice);
            return;
        }
        if (!r.ok())
            return fallito(r.errore);
        const auto o = r.json().object();
        m_cassa->accedi(o.value("email").toString(), o.value("password").toString());
    });
}

// ---------------------------------------------------------------- Impostazioni

DialogoCollegaCassa::DialogoCollegaCassa(const QUrl& server, const QString& apiKey, const QString& terminale, QWidget* parent)
    : QDialog(parent)
    , m_collegamento(new CollegamentoCassa(this))
{
    setObjectName("dialogo_collega_cassa");
    setWindowTitle(QStringLiteral("Collega la cassa"));
    setMinimumWidth(480);
    m_collegamento->configura(server, apiKey);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(nota(QStringLiteral("Serve una volta sola, col nome e il PIN di un amministratore. Poi questo PC "
                                          "resta collegato da solo."),
                           this));
    auto* form = new QFormLayout;
    m_cassa = new QLineEdit(terminale, this);
    m_cassa->setObjectName("collega_codice");
    m_cassa->setMaxLength(20);
    m_cassa->setPlaceholderText(QStringLiteral("es. CASSA1"));
    m_nome = new QLineEdit(this);
    m_nome->setObjectName("collega_nome");
    m_nome->setPlaceholderText(QStringLiteral("un amministratore"));
    m_pin = new QLineEdit(this);
    m_pin->setObjectName("collega_pin");
    m_pin->setEchoMode(QLineEdit::Password);
    m_pin->setInputMethodHints(Qt::ImhDigitsOnly);
    m_pin->setMaxLength(8);
    form->addRow(QStringLiteral("Questa cassa è"), m_cassa);
    form->addRow(QStringLiteral("Nome"), m_nome);
    form->addRow(QStringLiteral("PIN"), m_pin);
    layout->addLayout(form);
    layout->addWidget(new Tastierino({m_pin}, this, 44));
    m_sostituisci = new QCheckBox(QStringLiteral("Questo PC prende il posto di quello di prima"), this);
    m_sostituisci->setObjectName("collega_sostituisci");
    m_sostituisci->hide();
    layout->addWidget(m_sostituisci);
    m_stato = new QLabel(this);
    m_stato->setObjectName("collega_stato");
    m_stato->setWordWrap(true);
    m_stato->setTextFormat(Qt::PlainText);
    layout->addWidget(m_stato);
    auto* tasti = new QHBoxLayout;
    auto* annulla = new QPushButton(QStringLiteral("Annulla"), this);
    annulla->setAutoDefault(false);
    m_collega = new QPushButton(QStringLiteral("Collega"), this);
    m_collega->setObjectName("collega_ok");
    m_collega->setDefault(true);
    for (auto* b : {annulla, m_collega})
        b->setMinimumHeight(44);
    tasti->addStretch();
    tasti->addWidget(annulla);
    tasti->addWidget(m_collega);
    layout->addLayout(tasti);

    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_collega, &QPushButton::clicked, this, &DialogoCollegaCassa::avvia);
    connect(m_cassa, &QLineEdit::textEdited, this, [this] {   // un'altra cassa: la spunta va ridata
        m_sostituisci->setChecked(false);
        m_sostituisci->hide();
    });
    connect(m_collegamento, &CollegamentoCassa::entrato, this, [this] {
        m_collegamento->collega(m_cassa->text().trimmed().toUpper(), m_sostituisci->isChecked());
    });
    connect(m_collegamento, &CollegamentoCassa::daSostituire, this, [this](const QString& codice) {
        m_sostituisci->show();
        mostra(QStringLiteral("%1 è già collegata a un PC. Se è cambiato il PC mettere la spunta e premere di nuovo "
                              "Collega: quello di prima non potrà più collegarsi.").arg(codice), true);
    });
    connect(m_collegamento, &CollegamentoCassa::errore, this, [this](const QString& testo) {
        mostra(testo, true);
        m_pin->clear();
        m_pin->setFocus();
    });
    connect(m_collegamento, &CollegamentoCassa::collegata, this,
            [this](const QString& codice, const QString& account, const QString& refreshToken) {
        m_esitoCodice = codice;
        m_account = account;
        m_refreshToken = refreshToken;
        accept();
    });
    m_nome->setFocus();
}

void DialogoCollegaCassa::bloccaCodice(const QString& perche)
{
    m_cassa->setReadOnly(true);
    m_cassa->setEnabled(false);
    m_stato->setText(perche);
}

void DialogoCollegaCassa::mostra(const QString& testo, bool errore)
{
    m_stato->setText(testo);
    m_stato->setStyleSheet(errore ? QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()) : QString());
    m_collega->setEnabled(errore);
}

void DialogoCollegaCassa::avvia()
{
    if (m_collegamento->inCorso())
        return;
    if (!CollegamentoCassa::codiceValido(m_cassa->text().trimmed().toUpper()))
        return mostra(QStringLiteral("Nome della cassa: lettere, numeri, - e _ (es. CASSA1)."), true);
    if (m_nome->text().trimmed().isEmpty() || m_pin->text().isEmpty())
        return mostra(QStringLiteral("Scrivere nome e PIN di un amministratore."), true);
    mostra(QStringLiteral("Collegamento in corso…"), false);
    m_collegamento->entra(m_nome->text(), m_pin->text());
}

} // namespace mdr
