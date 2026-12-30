#include "dialogogiacenze.h"

#include "comune.h"
#include "core/quantita.h"
#include "tabellaserver.h"
#include "vistaserver.h"

#include <QDateTime>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QTableWidget>
#include <QVBoxLayout>

namespace mdr {

namespace {

constexpr int kCifreCodice = 6;            // da qui in su è un barcode finito nel campo dei pezzi
constexpr qint64 kTanti = 1000 * 1000;     // oltre mille pezzi si chiede conferma

QString testo(qint64 millesimi)
{
    return Quantita::fromMillesimi(millesimi).toString();
}

} // namespace

DialogoGiacenze::DialogoGiacenze(ClientServer& client, QWidget* parent)
    : QDialog(parent)
    , m_client(client)
{
    setObjectName("dialogo_giacenze");
    setWindowTitle(QStringLiteral("Giacenze sotto zero"));
    resize(900, 600);
    auto* layout = new QVBoxLayout(this);
    m_conteggio = new QLabel(this);
    m_conteggio->setObjectName("giacenze_conteggio");
    m_conteggio->setFont(fontGrande(font(), 13, true));
    layout->addWidget(m_conteggio);
    layout->addWidget(nota(QStringLiteral("Prima i più venduti. Contare i pezzi in negozio, scriverli sotto e premere Invio: si passa "
                                          "al prossimo. Si può smettere quando si vuole, ogni conta è già salvata."), this));
    m_codice = new QLineEdit(this);
    m_codice->setObjectName("giacenze_codice");
    m_codice->setPlaceholderText(QStringLiteral("Passare il lettore sull'articolo, o scrivere il codice e Invio"));
    connect(m_codice, &QLineEdit::returnPressed, this, [this] { cercaCodice(m_codice->text().trimmed()); });
    layout->addWidget(m_codice);

    m_tabella = new TabellaServer({
        {"codice", QStringLiteral("Codice")},
        {"descrizione", QStringLiteral("Articolo")},
        {"giacenza", QStringLiteral("Giacenza"), ColonnaServer::Quantita},
        {"venduto_anno", QStringLiteral("Venduti in un anno"), ColonnaServer::Quantita},
        {"ultima_vendita", QStringLiteral("Ultima vendita"), ColonnaServer::Testo,
         [](const QJsonObject& r) {
             const auto t = QDateTime::fromString(r.value("ultima_vendita").toString(), Qt::ISODateWithMs).toLocalTime();
             return t.isValid() ? t.toString(QStringLiteral("dd/MM/yyyy")) : QStringLiteral("—");
         }},
    }, this);
    m_tabella->setObjectName("giacenze_elenco");
    m_tabella->testoVuoto = QStringLiteral("Nessuna giacenza sotto zero");
    connect(m_tabella, &TabellaServer::selezioneCambiata, this, [this] {
        if (const auto r = m_tabella->selezionata())
            scegli(*r);
    });
    layout->addWidget(m_tabella, 1);

    m_articolo = new QLabel(this);
    m_articolo->setObjectName("giacenze_articolo");
    m_articolo->setFont(fontGrande(font(), 13, true));
    m_articolo->setWordWrap(true);
    layout->addWidget(m_articolo);
    auto* riga = new QHBoxLayout;
    riga->addWidget(new QLabel(QStringLiteral("Contati"), this));
    m_contati = new QLineEdit(this);
    m_contati->setObjectName("giacenze_contati");
    m_contati->setFont(fontGrande(font(), 15, true));
    m_contati->setMaximumWidth(140);
    m_contati->setPlaceholderText(QStringLiteral("0"));
    riga->addWidget(m_contati);
    m_registra = new QPushButton(QStringLiteral("Registra"), this);
    m_registra->setObjectName("giacenze_registra");
    m_registra->setMinimumHeight(38);
    riga->addWidget(m_registra);
    m_rifai = new QPushButton(QStringLiteral("Rifai l'ultima"), this);
    m_rifai->setObjectName("giacenze_rifai");
    m_rifai->setMinimumHeight(38);
    m_rifai->setToolTip(QStringLiteral("Torna all'articolo appena registrato, per correggere il numero"));
    m_rifai->setEnabled(false);
    riga->addWidget(m_rifai);
    m_esito = new QLabel(this);
    m_esito->setObjectName("giacenze_esito");
    m_esito->setWordWrap(true);
    riga->addWidget(m_esito, 1);
    layout->addLayout(riga);
    auto* chiudi = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(chiudi, &QDialogButtonBox::rejected, this, &QDialog::accept);
    layout->addWidget(chiudi);
    // Invio serve ai campi: nessun tasto deve prenderselo (e chiudere la finestra)
    for (auto* b : findChildren<QPushButton*>())
        b->setAutoDefault(false);
    connect(m_contati, &QLineEdit::returnPressed, this, &DialogoGiacenze::registra);
    connect(m_registra, &QPushButton::clicked, this, &DialogoGiacenze::registra);
    connect(m_rifai, &QPushButton::clicked, this, [this] {
        m_tabella->tabella()->clearSelection();
        scegli(m_ultima);
    });
    scegli({});
}

void DialogoGiacenze::carica()
{
    m_conteggio->setText(QStringLiteral("Caricamento…"));
    QPointer<DialogoGiacenze> io(this);
    m_client.rpc(QStringLiteral("giacenze_da_controllare"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (r.ok()) {
            io->mostra(r.json().object());
        } else {
            io->m_conteggio->clear();
            io->m_tabella->mostraErrore(r.errore);
        }
    });
}

void DialogoGiacenze::mostra(const QJsonObject& dati)
{
    m_articoli = dati.value("articoli").toInt();
    mostraConteggio();
    m_tabella->mostra(dati.value("righe").toArray());
    prossimo(0);
}

void DialogoGiacenze::mostraConteggio()
{
    m_conteggio->setText(m_articoli == 0   ? QStringLiteral("Nessuna giacenza sotto zero")
                         : m_articoli == 1 ? QStringLiteral("1 articolo con la giacenza sotto zero")
                                           : QStringLiteral("%1 articoli con la giacenza sotto zero").arg(m_articoli));
}

void DialogoGiacenze::scegli(const QJsonObject& articolo)
{
    m_corrente = articolo;
    const bool c = !articolo.isEmpty();
    m_articolo->setText(c ? QStringLiteral("%1 — nel programma %2").arg(articolo.value("descrizione").toString(),
                                                                         testo(articolo.value("giacenza").toInteger()))
                          : QStringLiteral("Nessun articolo scelto"));
    m_contati->setEnabled(c);
    m_registra->setEnabled(c && !m_inCorso);
    m_contati->clear();
    if (c)
        m_contati->setFocus();
}

void DialogoGiacenze::prossimo(int riga)
{
    auto* t = m_tabella->tabella();
    const int righe = int(m_tabella->righe().size());
    t->clearSelection();
    scegli({});
    if (righe > 0)
        t->selectRow(std::min(riga, righe - 1));
}

void DialogoGiacenze::cercaCodice(const QString& codice)
{
    m_codice->clear();
    if (codice.isEmpty())
        return;
    const auto righe = m_tabella->righe();
    for (int i = 0; i < righe.size(); ++i) {
        const auto r = righe[i].toObject();
        if (r.value("codice").toString().compare(codice, Qt::CaseInsensitive) == 0 || r.value("barcode").toArray().contains(codice)) {
            m_esito->clear();
            m_tabella->tabella()->clearSelection();
            m_tabella->tabella()->selectRow(i);
            return;
        }
    }
    // Fuori dall'elenco: si può contare lo stesso
    m_tabella->tabella()->clearSelection();
    scegli({});
    QPointer<DialogoGiacenze> io(this);
    cercaArticoloServer(m_client, codice, this, [io, codice](std::optional<QJsonObject> a, const QString& errore) {
        if (!io)
            return;
        if (!a) {
            io->m_esito->setText(errore.isEmpty() ? QStringLiteral("«%1» non trovato").arg(codice) : errore);
            return;
        }
        io->m_client.leggi(QStringLiteral("giacenze?select=quantita&articolo_id=eq.%1").arg(a->value("id").toString()),
                           [io, articolo = *a](const RispostaServer& r) mutable {
            if (!io)
                return;
            if (!r.ok()) {
                io->m_esito->setText(QStringLiteral("Errore: %1").arg(r.errore));
                return;
            }
            const auto q = r.json().array();
            articolo.insert("giacenza", q.isEmpty() ? QJsonValue(0) : q.first().toObject().value("quantita"));
            io->m_esito->clear();
            io->scegli(articolo);
        });
    });
}

void DialogoGiacenze::registra()
{
    if (m_corrente.isEmpty() || m_inCorso)
        return;
    const QString scritto = m_contati->text().trimmed();
    if (scritto.size() >= kCifreCodice && !scritto.contains(QLatin1Char(',')) && !scritto.contains(QLatin1Char('.'))) {
        m_contati->clear();
        cercaCodice(scritto);   // lettore passato col cursore qui: è il prossimo articolo, non una quantità
        return;
    }
    const auto q = Quantita::parse(scritto);
    if (scritto.isEmpty() || !q || *q < Quantita()) {
        m_esito->setText(QStringLiteral("Scrivere quanti ce ne sono (0 se non ce ne sono)"));
        return;
    }
    if (m_corrente.value("unita").toString() == QLatin1String("PZ") && q->millesimi() % 1000 != 0) {
        m_esito->setText(QStringLiteral("Si vende a pezzi: scrivere un numero intero"));
        return;
    }
    if (q->millesimi() > kTanti
        && QMessageBox::question(this, windowTitle(), QStringLiteral("Sono davvero %1?").arg(q->toString())) != QMessageBox::Yes)
        return;
    const auto articolo = m_corrente;
    const QString id = articolo.value("id").toString();
    const qint64 contati = q->millesimi();
    m_inCorso = true;
    m_registra->setEnabled(false);
    m_esito->setText(QStringLiteral("Registro…"));
    QPointer<DialogoGiacenze> io(this);
    m_client.rpc(QStringLiteral("rettifica_inventario"),
                 {{"p_articolo_id", id}, {"p_quantita_contata", contati}, {"p_note", QStringLiteral("Conta giacenze sotto zero")}},
                 [io, articolo, id, contati](const RispostaServer& r) {
        if (!io)
            return;
        io->m_inCorso = false;
        io->m_registra->setEnabled(!io->m_corrente.isEmpty());
        if (!r.ok()) {
            io->m_esito->setText(QStringLiteral("Non registrato: %1").arg(r.errore));
            return;
        }
        io->m_esito->setText(QStringLiteral("Registrato: %1, da %2 a %3")
                                 .arg(articolo.value("descrizione").toString(), testo(articolo.value("giacenza").toInteger()), testo(contati)));
        io->m_ultima = articolo;
        io->m_ultima.insert("giacenza", contati);
        io->m_rifai->setEnabled(true);
        auto righe = io->m_tabella->righe();
        int riga = -1;
        for (int i = 0; i < righe.size() && riga < 0; ++i)
            if (righe[i].toObject().value("id").toString() == id)
                riga = i;
        if (riga >= 0)
            righe.removeAt(riga);
        if (articolo.value("giacenza").toInteger() < 0 && io->m_articoli > 0)
            --io->m_articoli;
        io->mostraConteggio();
        if (righe.isEmpty() && io->m_articoli > 0) {
            io->carica();   // finite quelle mostrate: le prossime
            return;
        }
        if (riga >= 0)
            io->m_tabella->mostra(righe);
        io->prossimo(std::max(riga, 0));
        if (riga < 0)
            io->m_codice->setFocus();   // si stava andando col lettore
    });
}

} // namespace mdr
