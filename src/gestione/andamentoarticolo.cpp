#include "andamentoarticolo.h"

#include "comune.h"
#include "core/quantita.h"
#include "vistacruscotto.h"

#include <QDateTime>
#include <QJsonArray>
#include <QLocale>
#include <QPointer>
#include <QVBoxLayout>

namespace mdr {

AndamentoArticolo::AndamentoArticolo(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(4);
    m_titolo = new QLabel(this);
    m_titolo->setObjectName("andamento_titolo");
    m_titolo->setWordWrap(true);
    layout->addWidget(m_titolo);
    m_grafico = new GraficoBarre(this);
    m_grafico->setObjectName("andamento_grafico");
    layout->addWidget(m_grafico, 1);
    m_anni = new QLabel(this);   // poche righe: una tabella vera qui ne mostrerebbe una sola
    m_anni->setObjectName("andamento_anni");
    layout->addWidget(m_anni);
    m_arrivi = new QLabel(this);
    m_arrivi->setObjectName("andamento_arrivi");
    m_arrivi->setWordWrap(true);
    layout->addWidget(m_arrivi);
}

void AndamentoArticolo::impostaArticolo(const QString& id)
{
    m_id = id;
    m_letto.clear();
    ++m_richiesta;
    m_titolo->clear();
    m_arrivi->clear();
    m_grafico->imposta({}, {});
    m_anni->clear();
    if (isVisible())
        aggiorna();
}

void AndamentoArticolo::showEvent(QShowEvent* e)
{
    VistaServer::showEvent(e);
    if (m_letto != m_id)
        aggiorna();
}

void AndamentoArticolo::aggiorna()
{
    if (m_id.isEmpty())
        return;
    m_letto = m_id;
    m_titolo->setText(QStringLiteral("Caricamento…"));
    const int numero = ++m_richiesta;
    QPointer<AndamentoArticolo> io(this);
    m_client.rpc(QStringLiteral("andamento_articolo"), {{"p_articolo_id", m_id}}, [io, numero](const RispostaServer& r) {
        if (!io || numero != io->m_richiesta)
            return;
        if (r.ok()) {
            io->mostra(r.json().object());
        } else {
            io->m_titolo->clear();
            io->m_letto.clear();
            io->m_anni->setText(QStringLiteral("Errore: %1").arg(r.errore.toHtmlEscaped()));
        }
    });
}

void AndamentoArticolo::mostra(const QJsonObject& dati)
{
    QStringList etichette;
    QList<qint64> valori;
    qint64 totale = 0;
    for (const auto& v : dati.value("mesi").toArray()) {
        const auto o = v.toObject();
        const qint64 q = o.value("quantita").toInteger();
        etichette << QLocale(QLocale::Italian).standaloneMonthName(
            QDate::fromString(o.value("mese").toString(), Qt::ISODate).month(), QLocale::ShortFormat);
        valori << q / 10;   // il grafico divide per 100: da millesimi a unità
        totale += q;
    }
    m_titolo->setText(totale == 0 ? QStringLiteral("Nessuna vendita negli ultimi 12 mesi")
                                  : QStringLiteral("Ultimi 12 mesi: <b>%1</b> venduti").arg(Quantita::fromMillesimi(totale).toString()));
    m_grafico->setVisible(totale != 0);
    m_grafico->imposta(etichette, valori);
    // Gli ultimi tre anni (con quattro la finestra supera i 700 punti); il resto si vede in Vendite
    const auto anni = dati.value("anni").toArray();
    QString tabella;
    for (int i = 0; i < anni.size() && i < 3; ++i) {
        const auto o = anni[i].toObject();
        tabella += QStringLiteral("<tr><td><b>%1</b></td><td align='right'>%2</td><td align='right'>%3</td><td align='right'>%4</td></tr>")
                       .arg(o.value("anno").toInt())
                       .arg(Quantita::fromMillesimi(o.value("quantita").toInteger()).toString(),
                            euro(Money::fromCents(o.value("totale").toInteger())),
                            o.value("guadagno").isNull() ? QStringLiteral("—") : euro(Money::fromCents(o.value("guadagno").toInteger())));
    }
    m_anni->setText(tabella.isEmpty() ? QString()
                                      : QStringLiteral("<table cellspacing='0' cellpadding='2' width='100%'><tr><td>Anno</td><td align='right'>Venduti</td>"
                                                       "<td align='right'>Incasso</td><td align='right'>Guadagno</td></tr>%1</table>").arg(tabella));
    QStringList arrivi;
    for (const auto& v : dati.value("arrivi").toArray()) {
        const auto o = v.toObject();
        if (arrivi.size() == 3)
            break;
        arrivi << QStringLiteral("%1: %2 a %3 %4")
                      .arg(QDateTime::fromString(o.value("data_ora").toString(), Qt::ISODateWithMs).toLocalTime().toString(QStringLiteral("dd/MM/yy")),
                           Quantita::fromMillesimi(o.value("quantita").toInteger()).toString(),
                           euro(Money::fromCents(o.value("costo_unitario").toInteger())),
                           o.value("fornitore").toString().toHtmlEscaped()).trimmed();
    }
    m_arrivi->setText(arrivi.isEmpty() ? QStringLiteral("Ultimi arrivi: nessuno con questo programma")
                                       : QStringLiteral("Ultimi arrivi: ") + arrivi.join(QStringLiteral(" · ")));
}

} // namespace mdr
