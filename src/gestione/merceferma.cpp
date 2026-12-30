#include "merceferma.h"

#include "comune.h"
#include "tabellaserver.h"

#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QPointer>
#include <QVBoxLayout>

namespace mdr {

namespace {

QString giornoOMai(const QJsonObject& r, const char* campo, const QString& mai)
{
    const auto t = QDateTime::fromString(r.value(QLatin1String(campo)).toString(), Qt::ISODateWithMs).toLocalTime();
    return t.isValid() ? t.toString(QStringLiteral("dd/MM/yyyy")) : mai;
}

} // namespace

MerceFerma::MerceFerma(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    auto* barra = new QHBoxLayout;
    barra->addWidget(new QLabel(QStringLiteral("Non si vende da"), this));
    m_mesi = new QComboBox(this);
    m_mesi->setObjectName("ferma_mesi");
    for (const int m : {3, 6, 12, 24})
        m_mesi->addItem(m < 12 ? QStringLiteral("%1 mesi").arg(m) : m == 12 ? QStringLiteral("1 anno") : QStringLiteral("2 anni"), m);
    m_mesi->setCurrentIndex(1);
    connect(m_mesi, &QComboBox::activated, this, &MerceFerma::aggiorna);
    barra->addWidget(m_mesi);
    barra->addStretch();
    barra->addWidget(pulsanteEsporta(this, QStringLiteral("merce-ferma"), [this] {
        return QList<FoglioXlsx>{m_tabella->foglio(QStringLiteral("Merce ferma"))};
    }));
    layout->addLayout(barra);
    m_riepilogo = new QLabel(this);
    m_riepilogo->setObjectName("ferma_riepilogo");
    m_riepilogo->setFont(fontGrande(font(), 13, true));
    m_riepilogo->setWordWrap(true);
    layout->addWidget(m_riepilogo);
    m_nota = nota(QString(), this);
    m_nota->setObjectName("ferma_nota");
    layout->addWidget(m_nota);
    m_tabella = new TabellaServer({
        {"codice", QStringLiteral("Codice")},
        {"descrizione", QStringLiteral("Articolo")},
        {"giacenza", QStringLiteral("Giacenza"), ColonnaServer::Quantita},
        {"valore", QStringLiteral("Al costo €"), ColonnaServer::Euro},
        {"prezzo_vendita", QStringLiteral("Prezzo €"), ColonnaServer::Euro},
        {"ultima_vendita", QStringLiteral("Ultima vendita"), ColonnaServer::Testo,
         [](const QJsonObject& r) { return giornoOMai(r, "ultima_vendita", QStringLiteral("mai")); }},
        {"ultimo_carico", QStringLiteral("Ultimo arrivo"), ColonnaServer::Testo,
         [](const QJsonObject& r) { return giornoOMai(r, "ultimo_carico", QStringLiteral("—")); }},
    }, this);
    m_tabella->setObjectName("merce_ferma");
    m_tabella->testoVuoto = QStringLiteral("Nessun articolo fermo in questo periodo");
    m_tabella->setToolTip(QStringLiteral("Doppio clic per aprire l'articolo"));
    connect(m_tabella, &TabellaServer::attivata, this,
            [this](const QJsonObject& r) { emit articoloRichiesto(r.value("codice").toString()); });
    layout->addWidget(m_tabella, 1);
}

void MerceFerma::aggiorna()
{
    m_riepilogo->setText(QStringLiteral("Caricamento…"));
    const int numero = ++m_richiesta;
    QPointer<MerceFerma> io(this);
    m_client.rpc(QStringLiteral("merce_ferma"), {{"p_mesi", m_mesi->currentData().toInt()}}, [io, numero](const RispostaServer& r) {
        if (!io || numero != io->m_richiesta)
            return;
        if (r.ok()) {
            io->mostra(r.json().object());
        } else {
            io->m_riepilogo->clear();
            io->m_tabella->mostraErrore(r.errore);
        }
    });
}

void MerceFerma::mostra(const QJsonObject& d)
{
    const auto righe = d.value("righe").toArray();
    const int articoli = d.value("articoli").toInt();
    m_riepilogo->setText(articoli == 0 ? QStringLiteral("Niente merce ferma")
                                       : QStringLiteral("%1 %2 — %3 al costo").arg(articoli)
                                             .arg(articoli == 1 ? QStringLiteral("articolo fermo") : QStringLiteral("articoli fermi"),
                                                  euro(Money::fromCents(d.value("valore").toInteger()))));
    QStringList note{QStringLiteral("In giacenza, mai venduti né arrivati dal fornitore nel periodo. Se la giacenza è sbagliata, lo è anche il valore.")};
    if (const int n = d.value("senza_costo").toInt())
        note << QStringLiteral("%1 senza costo: contano zero.").arg(n);
    const QDate dal = QDateTime::fromString(d.value("storico_dal").toString(), Qt::ISODateWithMs).date();
    if (dal.isValid() && dal > QDate::currentDate().addMonths(-m_mesi->currentData().toInt()))
        note << QStringLiteral("Attenzione: le vendite nel programma cominciano solo dal %1, l'elenco non è completo.")
                    .arg(dal.toString(QStringLiteral("dd/MM/yyyy")));
    if (righe.size() < articoli)
        note << QStringLiteral("Sotto i primi %1, dal valore più alto.").arg(righe.size());
    m_nota->setText(note.join(QLatin1Char(' ')));
    m_tabella->mostra(righe);
}

} // namespace mdr
