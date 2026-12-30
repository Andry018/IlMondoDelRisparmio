#include "dialogoopenapi.h"

#include "comune.h"
#include "vistaserver.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <utility>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace mdr {

namespace {
std::function<IndirizziOpenapi(bool)>& indirizzi()
{
    static std::function<IndirizziOpenapi(bool)> f = indirizziOpenapi;
    return f;
}
} // namespace

void DialogoOpenapi::impostaIndirizzi(std::function<IndirizziOpenapi(bool)> f)
{
    indirizzi() = f ? std::move(f) : std::function<IndirizziOpenapi(bool)>(indirizziOpenapi);
}

DialogoOpenapi::DialogoOpenapi(ClientServer& client, const QJsonObject& stato, QWidget* parent)
    : QDialog(parent)
    , m_client(client)
{
    setWindowTitle(QStringLiteral("Collega Openapi (fatture elettroniche)"));
    setMinimumWidth(560);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(nota(QStringLiteral(
        "Le fatture elettroniche passano da Openapi, che le consegna allo SDI. Basta l'account Openapi "
        "del negozio: il programma crea da solo il permesso per le fatture e lo salva sul server."), this));

    auto* form = new QFormLayout;
    m_ambiente = new QComboBox(this);
    m_ambiente->setObjectName("ambiente_openapi");
    m_ambiente->addItem(QStringLiteral("Prova (sandbox): le fatture NON arrivano allo SDI"), false);
    m_ambiente->addItem(QStringLiteral("Produzione: fatture vere"), true);
    m_ambiente->setCurrentIndex(stato.value("ambiente").toString() == QLatin1String("produzione") ? 1 : 0);
    form->addRow(QStringLiteral("Ambiente"), m_ambiente);
    layout->addLayout(form);

    m_conAccount = new QRadioButton(QStringLiteral("Accedi con l'account Openapi (consigliato)"), this);
    auto* conToken = new QRadioButton(QStringLiteral("Ho già un token creato dalla console"), this);
    m_conAccount->setChecked(true);
    layout->addWidget(m_conAccount);
    layout->addWidget(conToken);

    m_pagine = new QStackedWidget(this);
    auto* paginaAccount = new QWidget(m_pagine);
    auto* fa = new QFormLayout(paginaAccount);
    m_email = new QLineEdit(stato.value("account").toString(), paginaAccount);
    m_email->setObjectName("email_openapi");
    m_email->setPlaceholderText(QStringLiteral("email con cui si entra in console.openapi.com"));
    m_apiKey = new QLineEdit(paginaAccount);
    m_apiKey->setObjectName("apikey_openapi");
    m_apiKey->setEchoMode(QLineEdit::Password);
    m_apiKey->setPlaceholderText(QStringLiteral("console.openapi.com → Authentication → APIKey"));
    m_passive = new QCheckBox(QStringLiteral("Ricevi anche le fatture dei fornitori"), paginaAccount);
    m_passive->setChecked(true);
    m_passive->setToolTip(QStringLiteral("Serve il codice destinatario PIC7CPS registrato sul sito dell'Agenzia delle Entrate"));
    fa->addRow(QStringLiteral("Email"), m_email);
    fa->addRow(QStringLiteral("APIKey"), m_apiKey);
    fa->addRow(QString(), m_passive);
    fa->addRow(QString(), nota(QStringLiteral("L'APIKey serve solo adesso e non viene salvata. Quella di prova e "
                                              "quella di produzione sono diverse."), paginaAccount));
    auto* paginaToken = new QWidget(m_pagine);
    auto* ft = new QFormLayout(paginaToken);
    m_token = new QLineEdit(paginaToken);
    m_token->setObjectName("token_openapi");
    m_token->setEchoMode(QLineEdit::Password);
    ft->addRow(QStringLiteral("Token"), m_token);
    ft->addRow(QString(), nota(QStringLiteral("Permessi necessari: POST IT-invoices, POST IT-invoices_validate, "
                                              "GET IT-invoices."), paginaToken));
    m_pagine->addWidget(paginaAccount);
    m_pagine->addWidget(paginaToken);
    layout->addWidget(m_pagine);
    connect(m_conAccount, &QRadioButton::toggled, this, [this](bool si) { m_pagine->setCurrentIndex(si ? 0 : 1); });

    m_avanzamento = new QLabel(this);
    m_avanzamento->setWordWrap(true);
    layout->addWidget(m_avanzamento);

    auto* pulsanti = new QDialogButtonBox(this);
    m_collega = pulsanti->addButton(QStringLiteral("Collega"), QDialogButtonBox::AcceptRole);
    m_collega->setObjectName("collega_openapi");
    m_scollega = pulsanti->addButton(QStringLiteral("Scollega"), QDialogButtonBox::DestructiveRole);
    m_scollega->setVisible(stato.value("collegato").toBool());
    pulsanti->addButton(QDialogButtonBox::Close);
    layout->addWidget(pulsanti);
    connect(m_collega, &QPushButton::clicked, this, &DialogoOpenapi::collega);
    connect(m_scollega, &QPushButton::clicked, this, &DialogoOpenapi::scollega);
    connect(pulsanti, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Dati del negozio: partita IVA e ragione sociale per l'azienda su Openapi
    QPointer<DialogoOpenapi> io(this);
    m_client.leggi(QStringLiteral("impostazioni?select=ragione_sociale,partita_iva,email"), [io](const RispostaServer& r) {
        if (io && r.ok() && !r.json().array().isEmpty())
            io->m_negozio = r.json().array().first().toObject();
    });
}

void DialogoOpenapi::occupato(bool si)
{
    m_collega->setEnabled(!si);
    m_scollega->setEnabled(!si);
    setCursor(si ? Qt::WaitCursor : Qt::ArrowCursor);
}

void DialogoOpenapi::collega()
{
    const bool produzione = m_ambiente->currentData().toBool();
    const QString piva = m_negozio.value("partita_iva").toString().remove(QLatin1String("IT")).trimmed();
    if (piva.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Inserire prima la partita IVA nella scheda Negozio."));
        return;
    }
    if (produzione && QMessageBox::question(this, windowTitle(),
            QStringLiteral("In produzione le fatture arrivano davvero allo SDI e una fattura inviata non si ritira "
                           "(si corregge solo con una nota di credito). Continuare?")) != QMessageBox::Yes)
        return;

    auto* oa = new CollegamentoOpenapi(indirizzi()(produzione), this);
    connect(oa, &CollegamentoOpenapi::passo, m_avanzamento, &QLabel::setText);
    QPointer<DialogoOpenapi> io(this);
    auto fatto = [io, oa, produzione](const EsitoOpenapi& e) {
        oa->deleteLater();
        if (!io)
            return;
        if (!e.ok) {
            io->occupato(false);
            io->m_avanzamento->setText(QString());
            QMessageBox::warning(io, io->windowTitle(), e.errore);
            return;
        }
        io->salva(e, produzione);
    };
    occupato(true);
    if (m_conAccount->isChecked()) {
        if (m_email->text().trimmed().isEmpty() || m_apiKey->text().trimmed().isEmpty()) {
            occupato(false);
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Inserire email e APIKey dell'account Openapi."));
            oa->deleteLater();
            return;
        }
        AziendaOpenapi az;
        az.partitaIva = piva;
        az.ragioneSociale = m_negozio.value("ragione_sociale").toString();
        az.email = m_negozio.value("email").toString().trimmed();
        if (az.email.isEmpty())
            az.email = m_email->text().trimmed();
        az.passive = m_passive->isChecked();
        m_chiave = m_apiKey->text().trimmed();
        oa->accedi(m_email->text(), m_apiKey->text(), az, fatto);
        m_apiKey->clear();
    } else {
        if (m_token->text().trimmed().isEmpty()) {
            occupato(false);
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Incollare il token di Openapi."));
            oa->deleteLater();
            return;
        }
        m_chiave.clear();
        oa->provaToken(m_token->text(), piva, fatto);
    }
}

void DialogoOpenapi::salva(const EsitoOpenapi& esito, bool produzione)
{
    m_avanzamento->setText(QStringLiteral("Salvataggio sul server…"));
    QJsonObject p{{"token", esito.token}, {"ambiente", produzione ? "produzione" : "prova"}};
    if (esito.scadenza.isValid())
        p.insert("scadenza", esito.scadenza.toUTC().toString(Qt::ISODate));
    if (m_conAccount->isChecked())
        p.insert("account", m_email->text().trimmed());
    QPointer<DialogoOpenapi> io(this);
    m_client.rpc(QStringLiteral("salva_configurazione_sdi"), {{"p", p}}, [io, esito](const RispostaServer& r) {
        if (!io)
            return;
        io->occupato(false);
        io->m_avanzamento->setText(QString());
        if (!r.ok()) {
            if (r.codice == QLatin1String("42501"))
                QMessageBox::warning(io, io->windowTitle(), QStringLiteral("Solo un amministratore può collegare Openapi."));
            else
                mostraErroreServer(io, io->windowTitle(), r);
            return;
        }
        if (io->m_chiave.isEmpty()) {
            io->fine(esito);
            return;
        }
        // APIKey sul server, nascosta come il token: serve al connettore per credito e consumi
        const QString chiave = std::exchange(io->m_chiave, QString());
        io->m_client.rpc(QStringLiteral("salva_chiave_openapi"), {{"p_api_key", chiave}},
                         [io, esito](const RispostaServer& k) {
            if (!io)
                return;
            auto e = esito;
            if (!k.ok())
                e.avvisi << (k.stato == 404 ? QStringLiteral("Server da aggiornare: credito e consumi non si vedranno")
                                            : QStringLiteral("APIKey non salvata: credito e consumi non si vedranno"));
            io->fine(e);
        });
    });
}

void DialogoOpenapi::fine(const EsitoOpenapi& esito)
{
    QPointer<DialogoOpenapi> io(this);
    {
        QString testo = QStringLiteral("Openapi collegato. Il server inizia a inviare le fatture entro un paio di minuti.");
        if (esito.creditoCentesimi >= 0)
            testo += QStringLiteral("\n\nCredito Openapi: € %1").arg(QString::number(esito.creditoCentesimi / 100.0, 'f', 2)
                                                                         .replace(QLatin1Char('.'), QLatin1Char(',')));
        if (esito.scadenza.isValid())
            testo += QStringLiteral("\nIl collegamento scade il %1: per rinnovarlo basta ricollegarsi.")
                         .arg(esito.scadenza.toLocalTime().toString(QStringLiteral("dd/MM/yyyy")));
        if (!esito.avvisi.isEmpty())
            testo += QStringLiteral("\n\nDa sistemare:\n• ") + esito.avvisi.join(QStringLiteral("\n• "));
        QMessageBox::information(io, io->windowTitle(), testo);
        if (io)
            io->accept();
    }
}

void DialogoOpenapi::scollega()
{
    if (QMessageBox::question(this, windowTitle(),
            QStringLiteral("Scollegare Openapi? Le fatture resteranno in coda e non partiranno finché non si ricollega.")) != QMessageBox::Yes)
        return;
    occupato(true);
    QPointer<DialogoOpenapi> io(this);
    m_client.rpc(QStringLiteral("rimuovi_configurazione_sdi"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        io->occupato(false);
        if (!r.ok()) {
            mostraErroreServer(io, io->windowTitle(), r);
            return;
        }
        io->accept();
    });
}

} // namespace mdr
