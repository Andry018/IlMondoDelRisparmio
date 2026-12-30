#include "dialogovariazioni.h"

#include "comune.h"
#include "schedaarticolo.h"
#include "stile.h"
#include "vistaserver.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace mdr {

namespace {

// Nell'ordine in cui interessano: prima quelli che fanno perdere soldi
enum class Caso { Perdita, Sospetto, Salito, Sceso, Primo, Uguale };

qint64 centesimi(const QJsonObject& a, const char* campo)
{
    return a.value(QLatin1String(campo)).toInteger();
}

Caso casoDi(const QJsonObject& a)
{
    const qint64 prima = centesimi(a, "costo_prima"), ora = centesimi(a, "costo_ora");
    if (a.value("sospetto").toBool())
        return Caso::Sospetto;
    if (a.value("in_perdita").toBool())
        return Caso::Perdita;
    if (prima <= 0)
        return Caso::Primo;
    return ora > prima ? Caso::Salito : ora < prima ? Caso::Sceso : Caso::Uguale;
}

QString testoCaso(Caso c)
{
    switch (c) {
    case Caso::Perdita: return QStringLiteral("In perdita");
    case Caso::Sospetto: return QStringLiteral("Costo da controllare");
    case Caso::Salito: return QStringLiteral("Costo salito");
    case Caso::Sceso: return QStringLiteral("Costo sceso");
    case Caso::Primo: return QStringLiteral("Primo costo");
    case Caso::Uguale: break;
    }
    return QStringLiteral("Uguale");
}

QString percento(double v)
{
    return QStringLiteral("%1%2%").arg(v > 0 ? QStringLiteral("+") : QString(), QLocale(QLocale::Italian).toString(v, 'f', 1));
}

QString margine(Money prezzo, Money costo, int aliquota)
{
    const auto m = costo > Money() ? margineBp(prezzo, costo, aliquota) : std::nullopt;
    return m ? QStringLiteral("%1%").arg(QLocale(QLocale::Italian).toString(*m / 100.0, 'f', 1)) : QStringLiteral("—");
}

} // namespace

DialogoVariazioni::DialogoVariazioni(ClientServer& client, const QString& documentoId, bool cambiaPrezzi, QWidget* parent)
    : QDialog(parent)
    , m_client(client)
    , m_documentoId(documentoId)
    , m_cambiaPrezzi(cambiaPrezzi)
{
    setObjectName("dialogo_variazioni");
    setWindowTitle(QStringLiteral("Riepilogo del carico: costi e prezzi"));
    resize(1080, 560);
    auto* layout = new QVBoxLayout(this);

    m_riepilogo = new QLabel(this);
    m_riepilogo->setObjectName("riepilogo_variazioni");
    m_riepilogo->setWordWrap(true);
    m_riepilogo->setStyleSheet(QStringLiteral("font-size: 15px"));
    layout->addWidget(m_riepilogo);

    m_soloCambiati = new QCheckBox(QStringLiteral("Nascondi gli articoli con il costo uguale"), this);
    layout->addWidget(m_soloCambiati);

    m_tabella = new QTableWidget(0, NumeroColonne, this);
    m_tabella->setObjectName("righe_variazioni");
    m_tabella->setHorizontalHeaderLabels({QString(), QStringLiteral("Articolo"), QStringLiteral("Situazione"),
                                          QStringLiteral("Costo prima €"), QStringLiteral("Costo ora €"),
                                          QStringLiteral("Variazione"), QStringLiteral("Prezzo €"),
                                          QStringLiteral("Guadagno"), QStringLiteral("Prezzo nuovo €")});
    m_tabella->horizontalHeaderItem(Guadagno)->setToolTip(
        QStringLiteral("Quanto resta sul prezzo senza IVA, prima e dopo questo carico, col prezzo di adesso"));
    m_tabella->horizontalHeaderItem(Nuovo)->setToolTip(
        QStringLiteral("Proposto dal ricarico dell'articolo; se non ne ha uno, tiene lo stesso guadagno di prima.\n"
                       "Si può correggere: doppio clic o F2"));
    m_tabella->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tabella->horizontalHeader()->setSectionResizeMode(Articolo, QHeaderView::Stretch);
    m_tabella->verticalHeader()->hide();
    m_tabella->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tabella->setColumnHidden(Scelta, !cambiaPrezzi);
    m_tabella->setColumnHidden(Nuovo, !cambiaPrezzi);
    layout->addWidget(m_tabella, 1);

    m_stato = new QLabel(this);
    m_stato->setObjectName("stato_variazioni");
    layout->addWidget(m_stato);

    auto* sotto = new QHBoxLayout;
    m_lascia = new QPushButton(style()->standardIcon(QStyle::SP_DialogApplyButton), QStringLiteral("Lascia i prezzi attuali"), this);
    m_lascia->setToolTip(QStringLiteral("Conferma il prezzo di adesso degli articoli spuntati: escono dai prezzi da rivedere"));
    m_applica = new QPushButton(style()->standardIcon(QStyle::SP_DialogSaveButton), QStringLiteral("Applica i prezzi nuovi agli spuntati"), this);
    m_applica->setObjectName("applica_variazioni");
    auto* chiudi = new QPushButton(style()->standardIcon(QStyle::SP_DialogCloseButton), QStringLiteral("Chiudi"), this);
    for (auto* b : {m_lascia, m_applica, chiudi})
        b->setAutoDefault(false);   // Invio in una cella non deve cambiare i prezzi
    m_lascia->setVisible(cambiaPrezzi);
    m_applica->setVisible(cambiaPrezzi);
    sotto->addStretch(1);
    sotto->addWidget(m_lascia);
    sotto->addWidget(m_applica);
    sotto->addWidget(chiudi);
    layout->addLayout(sotto);

    connect(chiudi, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_soloCambiati, &QCheckBox::toggled, this, &DialogoVariazioni::filtra);
    connect(m_applica, &QPushButton::clicked, this, [this] { applica(false); });
    connect(m_lascia, &QPushButton::clicked, this, [this] { applica(true); });
    connect(m_tabella, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (item->column() == Nuovo)
            ricalcolaRiga(item->row());
        aggiornaStato();
    });
    aggiornaStato();
}

void DialogoVariazioni::carica()
{
    m_stato->setText(QStringLiteral("Caricamento…"));
    QPointer<DialogoVariazioni> io(this);
    m_client.rpc(QStringLiteral("variazioni_carico"), {{"p_documento", m_documentoId}}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->m_riepilogo->setText(QStringLiteral("Il carico è registrato, ma il riepilogo non si apre."));
            io->m_stato->setText(QStringLiteral("Errore: %1").arg(r.errore));
            return;
        }
        io->mostra(r.json().array());
    });
}

void DialogoVariazioni::mostra(const QJsonArray& righe)
{
    QList<QJsonObject> ordinate;
    for (const auto& v : righe)
        ordinate << v.toObject();
    std::stable_sort(ordinate.begin(), ordinate.end(),
                     [](const QJsonObject& a, const QJsonObject& b) { return casoDi(a) < casoDi(b); });
    m_righe = {};
    for (const auto& a : ordinate)
        m_righe.append(a);

    int perdita = 0, sospetti = 0, saliti = 0, scesi = 0, uguali = 0;
    {
        const QSignalBlocker blocca(m_tabella);
        m_tabella->setRowCount(0);
        m_tabella->setRowCount(int(ordinate.size()));
        for (int i = 0; i < ordinate.size(); ++i) {
            const auto& a = ordinate.at(i);
            const auto caso = casoDi(a);
            const auto prima = Money::fromCents(centesimi(a, "costo_prima")), ora = Money::fromCents(centesimi(a, "costo_ora"));
            const auto prezzo = Money::fromCents(centesimi(a, "prezzo_attuale"));
            const auto proposto = Money::fromCents(centesimi(a, "prezzo_proposto"));
            const int aliquota = a.value("aliquota_bp").toInt();
            perdita += a.value("in_perdita").toBool();
            sospetti += caso == Caso::Sospetto;
            saliti += prima > Money() && ora > prima;
            scesi += prima > Money() && ora < prima;
            uguali += prima == ora;

            auto* scelta = new QTableWidgetItem;
            scelta->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
            // Spuntati solo gli aumenti sicuri: con un costo da controllare il prezzo proposto non vale
            scelta->setCheckState(proposto > prezzo && caso != Caso::Sospetto ? Qt::Checked : Qt::Unchecked);
            m_tabella->setItem(i, Scelta, scelta);
            m_tabella->setItem(i, Articolo, cella(QStringLiteral("%1 — %2").arg(a.value("codice").toString(), a.value("descrizione").toString())));
            auto* situazione = cella(testoCaso(caso));
            auto grassetto = situazione->font();
            grassetto.setBold(true);
            if (caso == Caso::Perdita || caso == Caso::Sospetto) {
                situazione->setFont(grassetto);
                situazione->setForeground(QBrush(coloriAttuali().pericolo));
                situazione->setToolTip(caso == Caso::Perdita
                    ? QStringLiteral("Il prezzo non copre il costo più l'IVA")
                    : QStringLiteral("Il costo è cambiato di oltre tre volte: forse è quello della confezione e non del pezzo"));
            } else if (caso == Caso::Sceso) {
                situazione->setForeground(QBrush(coloriAttuali().successo));
            }
            m_tabella->setItem(i, Situazione, situazione);
            m_tabella->setItem(i, CostoPrima, cella(prima > Money() ? prima.toString() : QStringLiteral("—"), true));
            m_tabella->setItem(i, CostoOra, cella(ora.toString(), true));
            m_tabella->setItem(i, Variazione, cella(prima <= Money() || prima == ora ? QString()
                : QStringLiteral("%1%2 (%3)").arg(ora > prima ? QStringLiteral("+") : QString(), (ora - prima).toString(),
                                                  percento((ora - prima).cents() * 100.0 / prima.cents())), true));
            m_tabella->setItem(i, Prezzo, cella(prezzo.toString(), true));
            const QString guadagnoPrima = margine(prezzo, prima, aliquota), guadagnoOra = margine(prezzo, ora, aliquota);
            m_tabella->setItem(i, Guadagno, cella(guadagnoPrima == guadagnoOra ? guadagnoOra
                                                      : QStringLiteral("%1 → %2").arg(guadagnoPrima, guadagnoOra), true));
            auto* nuovo = new QTableWidgetItem((proposto > Money() && caso != Caso::Sospetto ? proposto : prezzo).toString());
            nuovo->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            nuovo->setFont(grassetto);
            m_tabella->setItem(i, Nuovo, nuovo);
        }
        for (int i = 0; i < ordinate.size(); ++i)
            ricalcolaRiga(i);
    }

    QStringList parti;
    if (perdita)
        parti << QStringLiteral("<b style='color:%1'>%2 in perdita</b>").arg(coloriAttuali().pericolo.name()).arg(perdita);
    if (sospetti)
        parti << QStringLiteral("<b>%1 con un costo da controllare</b>").arg(sospetti);
    if (saliti)
        parti << (saliti == 1 ? QStringLiteral("1 costo salito") : QStringLiteral("%1 costi saliti").arg(saliti));
    if (scesi)
        parti << (scesi == 1 ? QStringLiteral("1 costo sceso") : QStringLiteral("%1 costi scesi").arg(scesi));
    if (uguali)
        parti << (uguali == 1 ? QStringLiteral("1 uguale") : QStringLiteral("%1 uguali").arg(uguali));
    m_riepilogo->setText(QStringLiteral("Carico registrato, %1: %2")
                             .arg(ordinate.size() == 1 ? QStringLiteral("1 articolo") : QStringLiteral("%1 articoli").arg(ordinate.size()),
                                  parti.isEmpty() ? QStringLiteral("nessun costo da confrontare") : parti.join(QStringLiteral(" · "))));
    m_soloCambiati->setVisible(uguali > 0 && uguali < ordinate.size());
    filtra();
    aggiornaStato();
}

void DialogoVariazioni::ricalcolaRiga(int riga)
{
    const QSignalBlocker blocca(m_tabella);
    const auto a = m_righe.at(riga).toObject();
    auto* item = m_tabella->item(riga, Nuovo);
    const auto nuovo = Money::parse(item->text());
    if (!nuovo || *nuovo <= Money()) {
        item->setForeground(QBrush(coloriAttuali().pericolo));
        item->setToolTip(QStringLiteral("Prezzo non valido"));
        return;
    }
    const auto costo = Money::fromCents(centesimi(a, "costo_ora"));
    const auto m = margineBp(*nuovo, costo, a.value("aliquota_bp").toInt());
    item->setForeground(m && *m < 0 ? QBrush(coloriAttuali().pericolo) : palette().text());
    item->setToolTip(QStringLiteral("Guadagno con questo prezzo: %1").arg(margine(*nuovo, costo, a.value("aliquota_bp").toInt())));
}

void DialogoVariazioni::filtra()
{
    for (int i = 0; i < m_tabella->rowCount(); ++i)
        m_tabella->setRowHidden(i, m_soloCambiati->isChecked() && casoDi(m_righe.at(i).toObject()) == Caso::Uguale);
}

void DialogoVariazioni::aggiornaStato()
{
    int spuntati = 0;
    for (int i = 0; i < m_tabella->rowCount(); ++i)
        spuntati += m_tabella->item(i, Scelta)->checkState() == Qt::Checked;
    m_stato->setText(!m_cambiaPrezzi || m_righe.isEmpty() ? QString()
                     : spuntati == 0 ? QStringLiteral("Nessun articolo spuntato: i prezzi restano come sono")
                     : spuntati == 1 ? QStringLiteral("1 articolo spuntato") : QStringLiteral("%1 articoli spuntati").arg(spuntati));
    m_applica->setEnabled(spuntati > 0);
    m_lascia->setEnabled(spuntati > 0);
}

void DialogoVariazioni::applica(bool lasciaAttuali)
{
    QJsonArray prezzi;
    int aumenti = 0, cali = 0;
    for (int i = 0; i < m_tabella->rowCount(); ++i) {
        if (m_tabella->item(i, Scelta)->checkState() != Qt::Checked)
            continue;
        const auto a = m_righe.at(i).toObject();
        const auto attuale = Money::fromCents(centesimi(a, "prezzo_attuale"));
        const auto nuovo = lasciaAttuali ? std::optional<Money>(attuale) : Money::parse(m_tabella->item(i, Nuovo)->text());
        if (!nuovo || *nuovo <= Money()) {
            m_soloCambiati->setChecked(false);
            m_tabella->setCurrentCell(i, Nuovo);
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Prezzo non valido per %1.").arg(a.value("descrizione").toString()));
            return;
        }
        prezzi.append(QJsonObject{{"articolo_id", a.value("articolo_id")}, {"prezzo_vendita", qint64(nuovo->cents())}});
        aumenti += *nuovo > attuale;
        cali += *nuovo < attuale;
    }
    if (prezzi.isEmpty())
        return;
    const QString quanti = prezzi.size() == 1 ? QStringLiteral("1 articolo") : QStringLiteral("%1 articoli").arg(prezzi.size());
    const QString domanda = lasciaAttuali
        ? QStringLiteral("Lasciare il prezzo attuale a %1?\n\nEscono dai prezzi da rivedere.").arg(quanti)
        : QStringLiteral("Applicare il prezzo nuovo a %1 (%2 aumenti, %3 ribassi)?\n\nLe casse li ricevono con la prossima "
                         "sincronizzazione; le etichette da ristampare vanno nella scheda Etichette.").arg(quanti).arg(aumenti).arg(cali);
    if (QMessageBox::question(this, windowTitle(), domanda) != QMessageBox::Yes)
        return;
    m_applica->setEnabled(false);
    m_lascia->setEnabled(false);
    QPointer<DialogoVariazioni> io(this);
    m_client.rpc(QStringLiteral("applica_prezzi"), {{"p", prezzi}}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, io->windowTitle(), r);
            io->aggiornaStato();
            return;
        }
        emit io->prezziCambiati();
        io->accept();
    });
}

} // namespace mdr
