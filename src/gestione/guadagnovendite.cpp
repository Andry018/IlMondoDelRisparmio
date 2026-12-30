#include "guadagnovendite.h"

#include "comune.h"
#include "tabellaserver.h"
#include "vistacruscotto.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLocale>
#include <QPointer>
#include <QVBoxLayout>


namespace mdr {

namespace {

QString percento(qint64 guadagno, qint64 netto)
{
    if (netto <= 0)
        return QStringLiteral("—");
    if (guadagno < -netto)
        return QStringLiteral("sotto costo");   // -3957% non dice niente a nessuno
    return QStringLiteral("%1%").arg(QLocale(QLocale::Italian).toString(100.0 * double(guadagno) / double(netto), 'f', 1));
}

QString margine(const QJsonObject& r)
{
    return percento(r.value("guadagno").toInteger(), r.value("netto").toInteger());
}

QString nomeGruppo(const QJsonObject& r)
{
    if (r.contains("mese")) {
        const QDate m = QDate::fromString(r.value("mese").toString(), Qt::ISODate);
        QString nome = QLocale(QLocale::Italian).toString(m, QStringLiteral("MMMM yyyy"));
        if (!nome.isEmpty())
            nome[0] = nome[0].toUpper();
        return nome;
    }
    return QStringLiteral("%1 — %2").arg(r.value("numero_reparto").toInt())
        .arg(r.value("descrizione").toString(QStringLiteral("reparto")));
}

} // namespace

GuadagnoVendite::GuadagnoVendite(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    auto* barra = new QHBoxLayout;
    m_riepilogo = new QLabel(this);
    m_riepilogo->setObjectName("guadagno_riepilogo");
    m_riepilogo->setFont(fontGrande(font(), 13, true));
    m_riepilogo->setWordWrap(true);
    barra->addWidget(m_riepilogo, 1);
    m_vista = new QComboBox(this);
    m_vista->setObjectName("guadagno_vista");
    m_vista->addItem(QStringLiteral("Articoli che rendono di più"), Migliori);
    m_vista->addItem(QStringLiteral("Articoli che rendono poco"), Scarsi);
    m_vista->addItem(QStringLiteral("Per reparto"), Reparti);
    m_vista->addItem(QStringLiteral("Per mese"), Mesi);
    connect(m_vista, &QComboBox::currentIndexChanged, this, &GuadagnoVendite::mostraVista);
    barra->addWidget(m_vista);
    auto* esporta = pulsanteEsporta(this, QStringLiteral("guadagno"), [this] {
        const bool gruppi = m_vista->currentData().toInt() >= Reparti;
        return QList<FoglioXlsx>{(gruppi ? m_gruppi : m_articoli)->foglio(m_vista->currentText().left(31))};
    });
    esporta->setText(QStringLiteral("Esporta elenco…"));   // quello in alto esporta le altre linguette
    barra->addWidget(esporta);
    layout->addLayout(barra);
    m_nota = nota(QString(), this);
    m_nota->setObjectName("guadagno_nota");
    layout->addWidget(m_nota);
    m_grafico = new GraficoBarre(this);
    m_grafico->setObjectName("guadagno_grafico");
    layout->addWidget(m_grafico, 1);
    m_articoli = new TabellaServer({
        {"codice", QStringLiteral("Codice")},
        {"descrizione", QStringLiteral("Articolo")},
        {"quantita", QStringLiteral("Venduti"), ColonnaServer::Quantita},
        {"netto", QStringLiteral("Senza IVA €"), ColonnaServer::Euro},
        {"costo", QStringLiteral("Costo €"), ColonnaServer::Euro},
        {"guadagno", QStringLiteral("Guadagno €"), ColonnaServer::Euro},
        {"margine_bp", QStringLiteral("%"), ColonnaServer::Euro, margine},
    }, this);
    m_articoli->setObjectName("guadagno_articoli");
    m_articoli->setToolTip(QStringLiteral("Doppio clic per aprire l'articolo"));
    m_articoli->evidenzia = [](const QJsonObject& r) { return r.value("guadagno").toInteger() < 0; };
    connect(m_articoli, &TabellaServer::attivata, this,
            [this](const QJsonObject& r) { emit articoloRichiesto(r.value("codice").toString()); });
    layout->addWidget(m_articoli, 2);
    m_gruppi = new TabellaServer({
        {"nome", QStringLiteral("Periodo o reparto"), ColonnaServer::Testo, nomeGruppo},
        {"netto", QStringLiteral("Senza IVA €"), ColonnaServer::Euro},
        {"costo", QStringLiteral("Costo €"), ColonnaServer::Euro},
        {"guadagno", QStringLiteral("Guadagno €"), ColonnaServer::Euro},
        {"margine", QStringLiteral("%"), ColonnaServer::Euro, margine},
        {"senza_costo", QStringLiteral("Senza costo €"), ColonnaServer::Euro},
    }, this);
    m_gruppi->setObjectName("guadagno_gruppi");
    m_gruppi->testoVuoto = QStringLiteral("Nessuna vendita nel periodo");
    layout->addWidget(m_gruppi, 2);
    mostraVista();
}

void GuadagnoVendite::aggiorna()
{
    if (!m_dal.isValid() || !m_al.isValid())
        return;
    m_riepilogo->setText(QStringLiteral("Caricamento…"));
    const int numero = ++m_richiesta;
    QPointer<GuadagnoVendite> io(this);
    m_client.rpc(QStringLiteral("guadagno"),
                 {{"p_dal", m_dal.toString(Qt::ISODate)}, {"p_al", m_al.toString(Qt::ISODate)}}, [io, numero](const RispostaServer& r) {
        if (!io || numero != io->m_richiesta)
            return;
        if (r.ok()) {
            io->mostra(r.json().object());
            return;
        }
        io->m_dati = {};
        io->mostraVista();
        io->m_riepilogo->clear();
        io->m_articoli->mostraErrore(r.errore);
        io->m_gruppi->mostraErrore(r.errore);
    });
}

void GuadagnoVendite::mostra(const QJsonObject& dati)
{
    m_dati = dati;
    const auto t = dati.value("totale").toObject();
    const qint64 netto = t.value("netto").toInteger(), guadagno = t.value("guadagno").toInteger();
    m_riepilogo->setText(netto == 0 ? QStringLiteral("Nessun guadagno da calcolare nel periodo")
                                    : QStringLiteral("Guadagno %1, il %2 del venduto senza IVA")
                                          .arg(euro(Money::fromCents(guadagno)), percento(guadagno, netto)));
    QString note = QStringLiteral("Venduto senza IVA meno il costo della merce; affitto, stipendi e altre spese non ci sono. "
                                  "Per le vendite di SystemApp vale il costo che l'articolo aveva all'importazione.");
    if (const qint64 s = t.value("senza_costo").toInteger())
        note += QStringLiteral(" <b>%1 di vendite sono fuori dal conto</b>: tasti dei reparti o articoli senza costo.")
                    .arg(euro(Money::fromCents(s)));
    const auto perdita = dati.value("in_perdita").toObject();
    if (const int n = perdita.value("articoli").toInt())
        note += QStringLiteral(" <b>%1 sotto costo, per %2</b>: se il costo è quello della confezione e non del pezzo, "
                               "va corretto (elenco «Articoli che rendono poco»).")
                    .arg(n == 1 ? QStringLiteral("1 articolo venduto") : QStringLiteral("%1 articoli venduti").arg(n),
                         euro(Money::fromCents(perdita.value("importo").toInteger())));
    m_nota->setText(note);
    mostraVista();
}

void GuadagnoVendite::mostraVista()
{
    const int vista = m_vista->currentData().toInt();
    m_articoli->setVisible(vista == Migliori || vista == Scarsi);
    m_gruppi->setVisible(vista == Reparti || vista == Mesi);
    const auto mesi = m_dati.value("mesi").toArray();
    m_grafico->setVisible(vista == Mesi && mesi.size() > 1);
    if (vista == Mesi) {
        QStringList etichette;
        QList<qint64> valori;
        for (const auto& v : mesi) {
            const QDate m = QDate::fromString(v.toObject().value("mese").toString(), Qt::ISODate);
            etichette << QLocale(QLocale::Italian).standaloneMonthName(m.month(), QLocale::ShortFormat);
            valori << v.toObject().value("guadagno").toInteger();
        }
        m_grafico->imposta(etichette, valori);
    }
    m_articoli->testoVuoto = vista == Scarsi ? QStringLiteral("Nessun articolo sotto il 10%") : QStringLiteral("Nessun articolo venduto nel periodo");
    m_articoli->mostra(m_dati.value(vista == Scarsi ? QStringLiteral("scarsi") : QStringLiteral("articoli")).toArray());
    m_gruppi->mostra(vista == Reparti ? m_dati.value("reparti").toArray() : mesi);
}

} // namespace mdr
