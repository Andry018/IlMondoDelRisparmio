#include "vistavendite.h"

#include "comune.h"
#include "core/barcode.h"
#include "dialogooperatore.h"
#include "locale/payloadvendita.h"
#include "vistacassa.h"
#include "stile.h"
#include "tastierino.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScroller>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>

namespace mdr {

namespace {

constexpr int Sotto = Qt::UserRole + 1;   // seconda riga della cella, più piccola

QString numeroDocumento(const VenditaLocale& v)
{
    return QStringLiteral("%1-%2").arg(v.azzeramento, 4, 10, QChar('0')).arg(v.numero, 4, 10, QChar('0'));
}

// Celle da leggere a distanza di braccio: testo grande e, sotto, una riga più piccola
class CellaGrande : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* p, const QStyleOptionViewItem& opzione, const QModelIndex& indice) const override
    {
        QStyleOptionViewItem o = opzione;
        initStyleOption(&o, indice);
        const QString testo = o.text;
        const QString sotto = indice.data(Sotto).toString();
        o.text.clear();
        o.state &= ~QStyle::State_HasFocus;
        const QWidget* w = o.widget;
        w->style()->drawControl(QStyle::CE_ItemViewItem, &o, p, w);

        const auto colore = indice.data(Qt::ForegroundRole);
        const QColor inchiostro = colore.isValid() ? colore.value<QBrush>().color() : coloriAttuali().testo;
        const QRect r = o.rect.adjusted(10, 5, -10, -5);
        const int allinea = int(o.displayAlignment & Qt::AlignHorizontal_Mask);
        p->save();
        p->setFont(fontGrande(o.font, 15, true));
        p->setPen(inchiostro);
        const int alta = p->fontMetrics().height();
        const int bassa = QFontMetrics(fontGrande(o.font, 11)).height();
        const QRect sopra(r.left(), sotto.isEmpty() ? r.top() : r.center().y() - (alta + bassa) / 2,
                          r.width(), sotto.isEmpty() ? r.height() : alta);
        p->drawText(sopra, allinea | Qt::AlignVCenter, p->fontMetrics().elidedText(testo, Qt::ElideRight, r.width()));
        if (!sotto.isEmpty()) {
            p->setFont(fontGrande(o.font, 11));
            p->setPen(colore.isValid() ? inchiostro : coloriAttuali().testoSecondario);
            p->drawText(QRect(r.left(), sopra.bottom() + 1, r.width(), bassa), allinea | Qt::AlignVCenter,
                        p->fontMetrics().elidedText(sotto, Qt::ElideRight, r.width()));
        }
        p->restore();
    }
};

QTableWidgetItem* cellaGrande(const QString& testo, const QString& sotto = {}, bool numero = false)
{
    auto* c = cella(testo, numero);
    c->setData(Sotto, sotto);
    return c;
}

// Righe alte, senza griglia né intestazioni, si scorre col dito. Non prende il fuoco: resta sul
// campo del lettore.
QTableWidget* nuovaTabella(int colonne, int stretch, int altezza, QWidget* parent)
{
    auto* t = new QTableWidget(0, colonne, parent);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    t->horizontalHeader()->hide();
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(altezza);
    t->setShowGrid(false);
    t->setAlternatingRowColors(true);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    t->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setFocusPolicy(Qt::NoFocus);
    t->setItemDelegate(new CellaGrande(t));
    QScroller::grabGesture(t->viewport(), QScroller::TouchGesture);
    return t;
}

// Dal tasto «Reso / cambio» della cassa: due tasti enormi, uno per caso
class DialogoScelta : public QDialog {
public:
    explicit DialogoScelta(QWidget* parent)
        : QDialog(parent)
    {
        setObjectName("scelta_reso_cambio");
        setWindowTitle(QStringLiteral("Reso o cambio"));
        setMinimumSize(780, 420);
        auto* layout = new QVBoxLayout(this);
        layout->setSpacing(16);
        auto* titolo = new QLabel(QStringLiteral("Cosa vuole il cliente?"), this);
        titolo->setFont(fontGrande(font(), 22, true));
        titolo->setAlignment(Qt::AlignCenter);
        layout->addWidget(titolo);
        auto* due = new QHBoxLayout;
        due->setSpacing(16);
        auto* reso = tastoGrande(QStringLiteral("RESO\n\nRiporta la merce\ne riprende i soldi"), QStringLiteral("scelta_reso"), 220, kArancio, this, 20);
        auto* cambio = tastoGrande(QStringLiteral("CAMBIO\n\nRiporta la merce\ne prende altro"), QStringLiteral("scelta_cambio"), 220, kVerde, this, 20);
        due->addWidget(reso, 1);
        due->addWidget(cambio, 1);
        layout->addLayout(due, 1);
        auto* torna = tastoGrande(QStringLiteral("Torna alla cassa"), QStringLiteral("scelta_torna"), 60, {}, this);
        layout->addWidget(torna);
        connect(reso, &QPushButton::clicked, this, [this] { done(int(VistaVendite::Scopo::Reso)); });
        connect(cambio, &QPushButton::clicked, this, [this] { done(int(VistaVendite::Scopo::Cambio)); });
        connect(torna, &QPushButton::clicked, this, &QDialog::reject);
    }
};

// Finestra di reso, pensata per il touch: per ogni riga i tasti − / + e "Tutto", in alto "Rendi
// tutto"; il rimborso parte dal pagamento dello scontrino. Leggendo un prodotto col lettore se ne
// aggiunge uno; l'Invio che manda il lettore non emette mai il reso.
class DialogoReso : public QDialog {
public:
    DialogoReso(const VenditaLocale& v, const QList<Quantita>& rendibili, bool cambio, const QUuid& articolo,
                std::function<QUuid(const QString&)> articoloDaCodice, QWidget* parent)
        : QDialog(parent)
        , m_righe(righeDaPayload(v.payload))
        , m_rendibili(rendibili)
        , m_cambio(cambio)
        , m_articoloDaCodice(std::move(articoloDaCodice))
    {
        setWindowTitle((cambio ? QStringLiteral("Cambio merce, scontrino %1") : QStringLiteral("Reso, scontrino %1")).arg(numeroDocumento(v)));
        resize(980, 660);
        setFocusPolicy(Qt::StrongFocus);
        auto* layout = new QVBoxLayout(this);
        auto* testa = new QHBoxLayout;
        auto* titoli = new QVBoxLayout;
        auto* titolo = new QLabel(QStringLiteral("Cosa riporta il cliente?"), this);
        titolo->setFont(fontGrande(font(), 20, true));
        titoli->addWidget(titolo);
        m_spiega = new QLabel(this);
        m_spiega->setObjectName("reso_spiega");
        m_spiega->setFont(fontGrande(font(), 12));
        titoli->addWidget(m_spiega);
        testa->addLayout(titoli, 1);
        auto* tutto = tastoGrande(QStringLiteral("Riporta tutto"), QStringLiteral("reso_tutto"), 60, {}, this);
        testa->addWidget(tutto);
        layout->addLayout(testa);

        m_tabella = nuovaTabella(3, 0, 72, this);
        m_tabella->setObjectName("reso_righe");
        m_tabella->setSelectionMode(QAbstractItemView::NoSelection);
        m_tabella->setColumnWidth(1, 340);
        m_tabella->setColumnWidth(2, 120);
        m_tabella->setRowCount(int(m_righe.size()));
        for (int i = 0; i < m_righe.size(); ++i) {
            const auto& r = m_righe[i];
            const bool finito = m_rendibili.value(i) <= Quantita();
            m_quanti << Quantita();
            QString sotto = QStringLiteral("Comprati %1 a %2").arg(r.quantita.toString(), euro(r.prezzoUnitario));
            if (finito)
                sotto += QStringLiteral("  ·  già resi tutti");
            else if (m_rendibili.value(i) < r.quantita)
                sotto += QStringLiteral("  ·  già resi %1").arg((r.quantita - m_rendibili.value(i)).toString());
            m_tabella->setItem(i, 0, cellaGrande(r.descrizione, sotto));
            m_tabella->setItem(i, 2, cellaGrande({}, {}, true));
            if (finito)
                m_tabella->item(i, 0)->setForeground(coloriAttuali().testoSecondario);
            auto* comandi = new QWidget(m_tabella);
            auto* lc = new QHBoxLayout(comandi);
            lc->setContentsMargins(4, 6, 4, 6);
            auto* meno = tastoGrande(QStringLiteral("−"), QStringLiteral("reso_meno_%1").arg(i), 56, {}, comandi, 20);
            auto* valore = new QLabel(QStringLiteral("0"), comandi);
            auto* piu = tastoGrande(QStringLiteral("+"), QStringLiteral("reso_piu_%1").arg(i), 56, {}, comandi, 20);
            auto* riga = tastoGrande(QStringLiteral("Tutti"), QStringLiteral("reso_riga_%1").arg(i), 56, {}, comandi, 14);
            valore->setObjectName(QStringLiteral("reso_quanti_%1").arg(i));
            valore->setMinimumWidth(64);
            valore->setAlignment(Qt::AlignCenter);
            valore->setFont(fontGrande(font(), 20, true));
            for (auto* b : {meno, piu, riga}) {
                b->setMinimumWidth(68);
                b->setEnabled(!finito);
            }
            lc->addWidget(meno);
            lc->addWidget(valore, 1);
            lc->addWidget(piu);
            lc->addWidget(riga);
            m_valori << valore;
            m_tabella->setCellWidget(i, 1, comandi);
            connect(meno, &QPushButton::clicked, this, [this, i] {
                const auto q = m_quanti[i] - Quantita::pezzi(1);
                imposta(i, q < Quantita() ? Quantita() : q);
            });
            connect(piu, &QPushButton::clicked, this, [this, i] { aggiungi(i); });
            connect(riga, &QPushButton::clicked, this, [this, i] {
                imposta(i, m_quanti[i] == m_rendibili.value(i) ? Quantita() : m_rendibili.value(i));
            });
        }
        layout->addWidget(m_tabella, 1);

        auto* conto = new QHBoxLayout;
        auto* inCosa = new QLabel(QStringLiteral("Soldi indietro in"), this);
        inCosa->setFont(fontGrande(font(), 14));
        conto->addWidget(inCosa);
        m_rimborso = new QComboBox(this);
        m_rimborso->setObjectName("reso_rimborso");
        m_rimborso->setFocusPolicy(Qt::NoFocus);
        m_rimborso->setMinimumSize(190, 54);
        m_rimborso->setFont(fontGrande(font(), 15, true));
        for (auto t : {TipoPagamento::Contanti, TipoPagamento::Carta, TipoPagamento::Bancomat})
            m_rimborso->addItem(nomePagamento(t), int(t));
        // Di solito si rimborsa come si è pagato
        if (const auto pagamenti = pagamentiDaPayload(v.payload); !pagamenti.isEmpty())
            m_rimborso->setCurrentIndex(std::max(0, m_rimborso->findData(int(pagamenti.first().tipo))));
        conto->addWidget(m_rimborso);
        if (cambio) {
            // Il valore della merce paga i prodotti nuovi come contanti (Carrello::conCreditoIncassato)
            m_rimborso->setCurrentIndex(m_rimborso->findData(int(TipoPagamento::Contanti)));
            inCosa->hide();
            m_rimborso->hide();
        }
        conto->addStretch();
        m_totale = new QLabel(this);
        m_totale->setObjectName("reso_totale");
        m_totale->setFont(fontGrande(font(), 22, true));
        conto->addWidget(m_totale);
        layout->addLayout(conto);

        auto* sotto = new QHBoxLayout;
        auto* lascia = tastoGrande(QStringLiteral("Lascia perdere"), QStringLiteral("reso_lascia"), 72, {}, this);
        m_emetti = tastoGrande(cambio ? QStringLiteral("AVANTI: passa i prodotti nuovi") : QStringLiteral("STAMPA IL RESO"),
                               QStringLiteral("reso_emetti"), 72, cambio ? kVerde : kArancio, this, 18);
        sotto->addWidget(lascia, 1);
        sotto->addWidget(m_emetti, 2);
        layout->addLayout(sotto);
        connect(tutto, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_righe.size(); ++i)
                m_quanti[i] = m_rendibili.value(i);
            ricalcola();
        });
        connect(m_emetti, &QPushButton::clicked, this, &QDialog::accept);
        connect(lascia, &QPushButton::clicked, this, &QDialog::reject);
        connect(m_rimborso, &QComboBox::currentIndexChanged, this, [this] { ricalcola(); });
        spiega();
        ricalcola();
        if (!articolo.isNull())
            aggiungiArticolo(articolo);   // il prodotto letto per trovare lo scontrino
        setFocus();
    }

    Carrello carrello() const { return m_carrello; }

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            const QString codice = std::exchange(m_letto, {}).trimmed();
            if (!codice.isEmpty() && !aggiungiArticolo(m_articoloDaCodice(codice)))
                spiega(QStringLiteral("Il prodotto letto (%1) non è in questo scontrino, o è già stato reso").arg(codice));
        } else if (!e->text().isEmpty() && e->text().at(0).isPrint()) {
            m_letto += e->text();
        } else {
            QDialog::keyPressEvent(e);
        }
    }

private:
    void spiega(const QString& errore = {})
    {
        m_spiega->setText(!errore.isEmpty() ? errore
                          : m_cambio ? QStringLiteral("Leggilo col lettore o tocca +. Dopo si passano i prodotti nuovi: paga solo la differenza.")
                                     : QStringLiteral("Leggilo col lettore o tocca +."));
        m_spiega->setStyleSheet(errore.isEmpty() ? QString() : QStringLiteral("color: %1; font-weight: bold;").arg(coloriAttuali().pericolo.name()));
    }

    // Uno in più del prodotto letto, sulla prima riga che ne ha ancora
    bool aggiungiArticolo(const QUuid& articolo)
    {
        if (articolo.isNull())
            return false;
        for (int i = 0; i < m_righe.size(); ++i)
            if (m_righe[i].articoloId == articolo && m_quanti[i] < m_rendibili.value(i)) {
                aggiungi(i);
                m_tabella->scrollToItem(m_tabella->item(i, 0));
                return true;
            }
        return false;
    }

    // Un pezzo alla volta; per peso o volume il + arriva al rendibile
    void aggiungi(int riga)
    {
        const auto q = m_quanti[riga] + Quantita::pezzi(1);
        imposta(riga, q > m_rendibili.value(riga) ? m_rendibili.value(riga) : q);
    }

    void imposta(int riga, Quantita q)
    {
        m_quanti[riga] = q;
        spiega();
        ricalcola();
    }

    void ricalcola()
    {
        m_carrello.svuota();
        for (int i = 0; i < m_righe.size(); ++i) {
            const bool si = m_quanti[i] > Quantita();
            m_valori[i]->setText(m_quanti[i].toString());
            m_valori[i]->setStyleSheet(si ? QStringLiteral("color: %1;").arg(coloriAttuali().avviso.name()) : QString());
            Money importo;
            if (si) {
                const auto r = OperazioniCassa::rigaReso(m_righe[i], m_quanti[i], m_righe[i].quantita - m_rendibili.value(i));
                importo = r.totale();
                m_carrello.aggiungiRiga(r);
            }
            m_tabella->item(i, 2)->setText(si ? importo.toString() : QString());
        }
        m_carrello.aggiungiPagamento({TipoPagamento(m_rimborso->currentData().toInt()), m_carrello.totale()});
        m_totale->setText((m_cambio ? QStringLiteral("Vale %1") : QStringLiteral("Da rendere %1")).arg(euro(m_carrello.totale())));
        m_emetti->setEnabled(!m_carrello.vuoto());
    }

    QList<RigaCarrello> m_righe;
    QList<Quantita> m_rendibili;
    QList<Quantita> m_quanti;
    QList<QLabel*> m_valori;
    bool m_cambio = false;
    std::function<QUuid(const QString&)> m_articoloDaCodice;
    QString m_letto;   // quello che sta scrivendo il lettore
    Carrello m_carrello;
    QTableWidget* m_tabella = nullptr;
    QComboBox* m_rimborso = nullptr;
    QLabel* m_spiega = nullptr;
    QLabel* m_totale = nullptr;
    QPushButton* m_emetti = nullptr;
};

} // namespace

VistaVendite::VistaVendite(ArchivioLocale& archivio, OperazioniCassa& operazioni, QWidget* parent)
    : QWidget(parent)
    , m_archivio(archivio)
    , m_op(operazioni)
{
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(8);

    // Istruzioni in grande, solo venendo dai tasti della cassa
    m_guida = new QWidget(this);
    m_guida->setObjectName("reso_guida");
    m_guida->setAttribute(Qt::WA_StyledBackground);
    auto* guida = new QHBoxLayout(m_guida);
    guida->setContentsMargins(12, 8, 8, 8);
    m_istruzioni = new QLabel(m_guida);
    m_istruzioni->setObjectName("reso_istruzioni");
    m_istruzioni->setWordWrap(true);
    m_istruzioni->setFont(fontGrande(font(), 15));
    guida->addWidget(m_istruzioni, 1);
    auto* torna = tastoGrande(QStringLiteral("Torna alla cassa"), QStringLiteral("reso_torna"), 56, {}, m_guida);
    guida->addWidget(torna);
    connect(torna, &QPushButton::clicked, this, [this] { finePreparazione(); emit finito(); });
    m_guida->hide();
    layout->addWidget(m_guida);

    // Ricerca e giorno
    auto* barra = new QHBoxLayout;
    m_cerca = new QLineEdit(this);
    m_cerca->setObjectName("vendite_cerca");
    m_cerca->setFont(fontGrande(font(), 15));
    m_cerca->setPlaceholderText(QStringLiteral("Leggi scontrino o prodotto, o scrivi il numero"));
    m_cerca->setToolTip(QStringLiteral("Il codice a barre in fondo allo scontrino, il numero intero (0003-0012) e il codice di un prodotto cercano "
                                       "in tutti i giorni. Solo 12: lo scontrino 12 del giorno scelto"));
    m_cerca->setClearButtonEnabled(true);
    barra->addWidget(m_cerca, 1);
    auto* numeri = tastoGrande(QStringLiteral("123"), QStringLiteral("vendite_numeri"), 52, {}, this);
    numeri->setCheckable(true);
    numeri->setToolTip(QStringLiteral("Numeri sullo schermo, per scrivere il numero dello scontrino"));
    barra->addWidget(numeri);
    barra->addSpacing(12);
    auto* prima = tastoGrande(QStringLiteral("◀"), QStringLiteral("vendite_giorno_prima"), 52, {}, this);
    barra->addWidget(prima);
    m_giorno = new QDateEdit(QDate::currentDate(), this);
    m_giorno->setCalendarPopup(true);
    m_giorno->setDisplayFormat(QStringLiteral("ddd dd/MM/yyyy"));
    m_giorno->setLocale(QLocale(QLocale::Italian));
    m_giorno->setFont(fontGrande(font(), 14, true));
    barra->addWidget(m_giorno);
    auto* dopo = tastoGrande(QStringLiteral("▶"), QStringLiteral("vendite_giorno_dopo"), 52, {}, this);
    barra->addWidget(dopo);
    auto* oggi = tastoGrande(QStringLiteral("Oggi"), QStringLiteral("vendite_oggi"), 52, {}, this);
    barra->addWidget(oggi);
    for (QWidget* w : {static_cast<QWidget*>(m_cerca), static_cast<QWidget*>(m_giorno)})
        w->setMinimumHeight(52);
    layout->addLayout(barra);

    auto* centro = new QHBoxLayout;
    centro->setSpacing(12);
    // A sinistra gli scontrini
    auto* sinistra = new QVBoxLayout;
    m_titoloElenco = new QLabel(this);
    m_titoloElenco->setObjectName("vendite_titolo");
    m_titoloElenco->setFont(fontGrande(font(), 13, true));
    m_titoloElenco->setWordWrap(true);
    sinistra->addWidget(m_titoloElenco);
    m_tabella = nuovaTabella(3, 1, 64, this);
    m_tabella->setObjectName("vendite");
    m_tabella->setColumnWidth(0, 92);
    m_tabella->setColumnWidth(2, 118);
    sinistra->addWidget(m_tabella, 1);
    m_numeri = new Tastierino({m_cerca}, this, 50);
    m_numeri->hide();
    sinistra->addWidget(m_numeri);
    m_totali = new QLabel(this);
    m_totali->setObjectName("vendite_totali");
    m_totali->setFont(fontGrande(font(), 12));
    m_totali->setWordWrap(true);
    sinistra->addWidget(m_totali);
    centro->addLayout(sinistra, 9);

    // A destra i prodotti di quello scelto
    auto* destra = new QVBoxLayout;
    m_intestazione = new QLabel(this);
    m_intestazione->setObjectName("vendite_intestazione");
    m_intestazione->setFont(fontGrande(font(), 18, true));
    m_intestazione->setWordWrap(true);
    destra->addWidget(m_intestazione);
    m_sotto = new QLabel(this);
    m_sotto->setObjectName("vendite_sotto");
    m_sotto->setFont(fontGrande(font(), 12));
    m_sotto->setWordWrap(true);
    destra->addWidget(m_sotto);
    m_dettaglio = nuovaTabella(3, 1, 60, this);
    m_dettaglio->setObjectName("vendite_prodotti");
    m_dettaglio->setSelectionMode(QAbstractItemView::NoSelection);
    m_dettaglio->setColumnWidth(0, 84);
    m_dettaglio->setColumnWidth(2, 118);
    destra->addWidget(m_dettaglio, 1);
    m_totale = new QLabel(this);
    m_totale->setObjectName("vendite_totale");
    m_totale->setFont(fontGrande(font(), 24, true));
    m_totale->setAlignment(Qt::AlignRight);
    destra->addWidget(m_totale);
    centro->addLayout(destra, 11);
    layout->addLayout(centro, 1);

    // Sotto, i comandi
    auto* comandi = new QHBoxLayout;
    comandi->setSpacing(10);
    m_annulla = tastoGrande(QStringLiteral("Annulla\nscontrino"), QStringLiteral("vendite_annulla"), 76, {}, this);
    m_fattura = tastoGrande(QStringLiteral("Fattura"), QStringLiteral("vendite_fattura"), 76, {}, this);
    m_cambio = tastoGrande(QString(), QStringLiteral("vendite_cambio"), 76, kVerde, this);
    m_reso = tastoGrande(QString(), QStringLiteral("vendite_reso"), 76, kArancio, this);
    for (auto* b : {m_annulla, m_fattura, m_cambio, m_reso})
        comandi->addWidget(b, 1);
    layout->addLayout(comandi);

    connect(m_giorno, &QDateEdit::dateChanged, this, [this] {
        {
            const QSignalBlocker fermo(m_cerca);
            m_cerca->clear();   // cambiando giorno si guardano gli scontrini di quel giorno
        }
        aggiorna();
        m_cerca->setFocus();
    });
    for (auto* b : {numeri, prima, dopo, oggi})
        b->setMinimumWidth(56);
    const auto vai = [this](const QDate& giorno) {
        if (giorno != m_giorno->date()) {
            m_giorno->setDate(giorno);
            return;
        }
        m_cerca->clear();
        aggiorna();
    };
    connect(oggi, &QPushButton::clicked, this, [vai] { vai(QDate::currentDate()); });
    connect(prima, &QPushButton::clicked, this, [this, vai] { vai(m_giorno->date().addDays(-1)); });
    connect(dopo, &QPushButton::clicked, this, [this, vai] { vai(std::min(m_giorno->date().addDays(1), QDate::currentDate())); });
    connect(numeri, &QPushButton::toggled, this, [this](bool si) {
        m_numeri->setVisible(si);
        m_totali->setVisible(!si);
        m_cerca->setFocus();
    });
    connect(m_tabella, &QTableWidget::itemSelectionChanged, this, &VistaVendite::mostraDettaglio);
    connect(m_cerca, &QLineEdit::textChanged, this, &VistaVendite::aggiorna);
    connect(m_cerca, &QLineEdit::returnPressed, this, &VistaVendite::invio);
    connect(m_annulla, &QPushButton::clicked, this, &VistaVendite::annulla);
    connect(m_reso, &QPushButton::clicked, this, &VistaVendite::reso);
    connect(m_cambio, &QPushButton::clicked, this, &VistaVendite::cambio);
    connect(m_fattura, &QPushButton::clicked, this, [this] {
        if (const auto v = selezionata())
            emit fatturaRichiesta(v->id);
    });
    setFocusProxy(m_cerca);
    mostraTasti();
    aggiorna();
}

QList<VenditaLocale> VistaVendite::trova(const QString& testo)
{
    static const QRegularExpression intero(QStringLiteral("^(\\d{4})-?(\\d{4})$"));
    static const QRegularExpression breve(QStringLiteral("^\\d{1,4}$"));
    m_articolo = QUuid();
    m_avviso.clear();
    if (testo.isEmpty())
        return m_archivio.vendite(m_giorno->date());

    // Codice a barre in fondo allo scontrino
    if (!idDaCodiceScontrino(testo).isEmpty()) {
        const auto v = m_archivio.venditeDaCodice(testo);
        if (v.isEmpty())
            m_avviso = QStringLiteral("Questo scontrino non è su questa cassa: cercarlo sulla cassa che l'ha fatto.");
        return v;
    }
    // Numero breve: del giorno scelto
    QList<VenditaLocale> v;
    if (breve.match(testo).hasMatch())
        for (const auto& x : m_archivio.vendite(m_giorno->date()))
            if (x.numero == testo.toInt())
                v << x;
    // Prodotto (codice o barcode): tutti gli scontrini che lo contengono
    if (testo.size() >= 4)
        if (const auto a = m_archivio.cerca(testo)) {
            m_articolo = a->id;
            for (const auto& x : m_archivio.venditeConArticolo(a->id))
                if (std::none_of(v.cbegin(), v.cend(), [&](const VenditaLocale& y) { return y.id == x.id; }))
                    v << x;
            if (v.isEmpty())
                m_avviso = QStringLiteral("%1: su questa cassa non risulta venduto.").arg(a->descrizione);
            return v;
        }
    // Numero intero, anche senza trattino (sul tastierino non c'è)
    if (const auto m = intero.match(testo); m.hasMatch())
        v = m_archivio.venditeDaNumero(m.captured(1).toInt(), m.captured(2).toInt());
    if (v.isEmpty())
        m_avviso = QStringLiteral("Nessuno scontrino trovato.");
    return v;
}

void VistaVendite::aggiorna()
{
    const auto selezione = selezionata();
    const QString testo = m_cerca->text().trimmed();
    m_vendite = trova(testo);
    // Per rendere, cambiare o fatturare servono solo le vendite buone
    if (m_scopo == Scopo::Reso || m_scopo == Scopo::Cambio || m_scopo == Scopo::Fattura) {
        m_vendite.removeIf([](const VenditaLocale& v) { return v.tipo != QLatin1String("vendita") || v.stato != QLatin1String("completata"); });
        if (m_vendite.isEmpty() && !testo.isEmpty() && m_avviso.isEmpty())
            m_avviso = QStringLiteral("È già stato annullato, o è un reso: non si può usare.");
    }

    const bool cercato = !testo.isEmpty();
    m_titoloElenco->setText(!cercato                ? (m_vendite.isEmpty() ? QStringLiteral("Nessuno scontrino in questo giorno")
                                                                           : QStringLiteral("Tocca uno scontrino"))
                            : m_vendite.isEmpty()   ? m_avviso
                            : m_vendite.size() == 1 ? QStringLiteral("Trovato")
                                                    : QStringLiteral("Trovati %1: tocca quello giusto").arg(m_vendite.size()));
    int scelta = -1;
    {
        const QSignalBlocker fermo(m_tabella);
        m_tabella->clearSelection();
        m_tabella->setRowCount(int(m_vendite.size()));
        for (int i = 0; i < m_vendite.size(); ++i) {
            const auto& v = m_vendite[i];
            const bool reso = v.tipo == QLatin1String("reso");
            const bool annullata = v.stato == QLatin1String("annullata");
            QStringList pagamenti;
            for (const auto& p : pagamentiDaPayload(v.payload))
                pagamenti << nomePagamento(p.tipo);
            const QString sotto = annullata      ? QStringLiteral("ANNULLATO")
                                  : reso         ? QStringLiteral("RESO")
                                  : v.daVerificare ? QStringLiteral("RIFIUTATO DAL SERVER")
                                                 : pagamenti.join(QStringLiteral(" + "));
            const QDate giorno = v.dataOra.date();
            m_tabella->setItem(i, 0, cellaGrande(v.dataOra.toString(QStringLiteral("HH:mm")),
                                                 !cercato ? QString()
                                                 : giorno == QDate::currentDate() ? QStringLiteral("oggi")
                                                                                  : giorno.toString(QStringLiteral("dd/MM/yy"))));
            m_tabella->setItem(i, 1, cellaGrande(numeroDocumento(v), sotto));
            m_tabella->setItem(i, 2, cellaGrande((reso ? QStringLiteral("-") : QString()) + v.totale.toString(), {}, true));
            if (annullata || reso || v.daVerificare)
                for (int c = 0; c < m_tabella->columnCount(); ++c)
                    m_tabella->item(i, c)->setForeground(annullata ? coloriAttuali().testoSecondario : coloriAttuali().pericolo);
            if (selezione && selezione->id == v.id)
                scelta = i;
        }
        // Un solo risultato: già scelto
        if (cercato && m_vendite.size() == 1)
            scelta = 0;
        if (scelta >= 0)
            m_tabella->selectRow(scelta);
    }
    mostraTotali();
    mostraDettaglio();
}

void VistaVendite::mostraTotali()
{
    const auto giorno = m_cerca->text().trimmed().isEmpty() && m_scopo == Scopo::Niente ? m_vendite : m_archivio.vendite(m_giorno->date());
    Money vendite, resi;
    int quante = 0, annullate = 0;
    for (const auto& v : giorno) {
        if (v.stato == QLatin1String("annullata")) {
            ++annullate;
        } else if (v.tipo == QLatin1String("reso")) {
            resi += v.totale;
        } else {
            vendite += v.totale;
            ++quante;
        }
    }
    QString testo = QStringLiteral("<b>%1 scontrini, %2</b>").arg(quante).arg(euro(vendite - resi));
    if (!resi.isZero())
        testo += QStringLiteral(" · resi %1").arg(euro(resi));
    if (annullate)
        testo += QStringLiteral(" · annullati %1").arg(annullate);
    m_totali->setText(testo);
}

void VistaVendite::cerca(const QString& testo)
{
    m_cerca->setText(testo);
}

void VistaVendite::invio()
{
    m_cerca->selectAll();   // la prossima lettura prende il posto di questa
    if (m_cerca->text().trimmed().isEmpty() || m_vendite.size() != 1 || !selezionata())
        return;
    if (m_scopo == Scopo::Reso)
        reso();
    else if (m_scopo == Scopo::Cambio)
        cambio();
}

std::optional<VenditaLocale> VistaVendite::selezionata() const
{
    const int riga = m_tabella ? m_tabella->currentRow() : -1;
    if (riga < 0 || riga >= m_vendite.size() || m_tabella->selectedItems().isEmpty())
        return std::nullopt;
    return m_vendite[riga];
}

void VistaVendite::mostraTasti()
{
    const bool tutti = m_scopo == Scopo::Niente || m_scopo == Scopo::Scegli;
    m_annulla->setVisible(tutti);
    m_fattura->setVisible(tutti || m_scopo == Scopo::Fattura);
    m_cambio->setVisible(tutti || m_scopo == Scopo::Cambio);
    m_reso->setVisible(tutti || m_scopo == Scopo::Reso);
    m_fattura->setText(tutti ? QStringLiteral("Fattura") : QStringLiteral("AVANTI: fattura di questo scontrino"));
    m_cambio->setText(tutti ? QStringLiteral("CAMBIO\nprende altro") : QStringLiteral("AVANTI: cosa riporta?"));
    m_reso->setText(tutti ? QStringLiteral("RESO\nsoldi indietro") : QStringLiteral("AVANTI: cosa riporta?"));
}

void VistaVendite::mostraDettaglio()
{
    const auto v = selezionata();
    const bool buona = v && v->tipo == QLatin1String("vendita") && v->stato == QLatin1String("completata");
    for (auto* b : {m_annulla, m_reso, m_cambio, m_fattura})
        b->setEnabled(buona);
    m_intestazione->setVisible(v.has_value());
    m_dettaglio->setVisible(v.has_value());
    m_totale->setVisible(v.has_value());
    if (!v) {
        m_sotto->setText(QStringLiteral("Qui compaiono i prodotti dello scontrino scelto."));
        m_sotto->setAlignment(Qt::AlignCenter);
        m_dettaglio->setRowCount(0);
        return;
    }

    const bool reso = v->tipo == QLatin1String("reso");
    const bool annullata = v->stato == QLatin1String("annullata");
    m_intestazione->setText(QStringLiteral("%1 %2%3").arg(reso ? QStringLiteral("Reso") : QStringLiteral("Scontrino"), numeroDocumento(*v),
                                                          annullata ? QStringLiteral(" (annullato)") : QString()));
    QStringList sotto{QLocale(QLocale::Italian).toString(v->dataOra, QStringLiteral("dddd d MMMM yyyy, HH:mm"))};
    for (const auto& p : pagamentiDaPayload(v->payload))
        sotto << QStringLiteral("%1 %2").arg(nomePagamento(p.tipo), p.importo.toString());
    if (!v->origine.isNull())
        if (const auto o = m_archivio.vendita(v->origine))
            sotto << QStringLiteral("merce dello scontrino %1").arg(numeroDocumento(*o));
    if (v->daVerificare)
        sotto << QStringLiteral("RIFIUTATO dal server: %1").arg(v->erroreServer);
    else if (!v->inviata)
        sotto << QStringLiteral("da mandare al server");
    m_sotto->setAlignment(Qt::AlignLeft);
    m_sotto->setText(sotto.join(QStringLiteral("  ·  ")));
    m_totale->setText(QStringLiteral("%1 %2").arg(reso ? QStringLiteral("Reso") : QStringLiteral("Totale"), euro(v->totale)));

    const auto righe = righeDaPayload(v->payload);
    m_dettaglio->setRowCount(int(righe.size()));
    for (int i = 0; i < righe.size(); ++i) {
        const auto& r = righe[i];
        QStringList note;
        if (r.quantita != Quantita::pezzi(1))
            note << QStringLiteral("%1 l'uno").arg(r.prezzoUnitario.toString());
        if (!r.sconto.isZero())
            note << QStringLiteral("sconto %1").arg(r.sconto.toString());
        note << (r.iva.natura.isEmpty() ? QStringLiteral("IVA %1%").arg(r.iva.basisPoints / 100.0) : QStringLiteral("IVA %1").arg(r.iva.natura));
        m_dettaglio->setItem(i, 0, cellaGrande(r.quantita.toString() + QStringLiteral(" ×"), {}, true));
        m_dettaglio->setItem(i, 1, cellaGrande(r.descrizione, note.join(QStringLiteral("  ·  "))));
        m_dettaglio->setItem(i, 2, cellaGrande(r.totale().toString(), {}, true));
    }
}

void VistaVendite::annulla()
{
    const auto v = selezionata();
    if (!v)
        return;
    if (QMessageBox::question(this, QStringLiteral("Annulla vendita"),
                              QStringLiteral("Emettere il documento di annullo per la vendita %1 di %2?\n"
                                             "La merce torna in giacenza.")
                                  .arg(numeroDocumento(*v), euro(v->totale))) != QMessageBox::Yes)
        return;
    if (!assicuraOperatore(this, m_archivio, m_op))
        return;

    const auto esito = m_op.annulla(v->id);
    if (!esito.ok) {
        QMessageBox::warning(this, QStringLiteral("Annulla vendita"), esito.errore);
        return;
    }
    if (!esito.salvata)
        QMessageBox::critical(this, QStringLiteral("Archivio locale"),
                              QStringLiteral("Annullo emesso dal registratore ma NON salvato:\n%1\n\n%2")
                                  .arg(esito.errore, testoNonSalvata(esito.daParte)));
    emit documentoEmesso();
    aggiorna();
}

std::optional<VistaVendite::Scopo> VistaVendite::chiediResoCambio()
{
    DialogoScelta d(this);
    const int scelta = esegui(d);
    if (scelta == int(Scopo::Reso) || scelta == int(Scopo::Cambio))
        return Scopo(scelta);
    return std::nullopt;
}

void VistaVendite::prepara(Scopo scopo)
{
    m_scopo = scopo;
    const QString cerca = QStringLiteral("leggi il <b>codice a barre dello scontrino</b> o del <b>prodotto</b>");
    m_istruzioni->setText(scopo == Scopo::Reso     ? QStringLiteral("<b>RESO</b>: ") + cerca
                          : scopo == Scopo::Cambio ? QStringLiteral("<b>CAMBIO</b>: ") + cerca
                          : scopo == Scopo::Fattura ? QStringLiteral("<b>FATTURA</b>: tocca lo scontrino, o leggi il suo codice a barre")
                                                    : QStringLiteral("<b>Cosa faccio con questo scontrino?</b> Scegli qui sotto"));
    m_guida->setStyleSheet(QStringLiteral("#reso_guida { background: %1; border-radius: 8px; } #reso_istruzioni { color: white; background: transparent; }")
                               .arg((scopo == Scopo::Reso ? kArancio : scopo == Scopo::Cambio ? kVerde : kBlu).name()));
    mostraTasti();
    m_tabella->clearSelection();   // niente scontrino già scelto per sbaglio
    {
        const QSignalBlocker a(m_giorno), b(m_cerca);
        m_giorno->setDate(QDate::currentDate());
        m_cerca->clear();
    }
    aggiorna();
    m_guida->show();
    m_cerca->setFocus();
}

void VistaVendite::finePreparazione()
{
    if (m_scopo == Scopo::Niente)
        return;
    m_scopo = Scopo::Niente;
    m_guida->hide();
    mostraTasti();
    const QSignalBlocker fermo(m_cerca);
    m_cerca->clear();
    aggiorna();
}

std::optional<VenditaLocale> VistaVendite::rendibile()
{
    const auto v = selezionata();
    if (!v || v->tipo != QLatin1String("vendita") || v->stato != QLatin1String("completata"))
        return std::nullopt;
    if (!assicuraOperatore(this, m_archivio, m_op))
        return std::nullopt;
    const auto rendibili = m_op.quantitaRendibili(v->id);
    if (std::all_of(rendibili.cbegin(), rendibili.cend(), [](Quantita q) { return q <= Quantita(); })) {
        QMessageBox::information(this, QStringLiteral("Reso"), QStringLiteral("La merce di questo scontrino è già stata resa tutta."));
        return std::nullopt;
    }
    return v;
}

void VistaVendite::cambio()
{
    const auto v = rendibile();
    if (!v)
        return;
    DialogoReso dialogo(*v, m_op.quantitaRendibili(v->id), true, m_articolo, [this](const QString& c) { return articoloDaCodice(c); }, this);
    if (esegui(dialogo) != QDialog::Accepted || dialogo.carrello().vuoto())
        return;
    finePreparazione();
    emit cambioScelto({v->id, numeroDocumento(*v), dialogo.carrello()});
}

QUuid VistaVendite::articoloDaCodice(const QString& codice) const
{
    const auto a = m_archivio.cerca(codice);
    return a ? a->id : QUuid();
}

void VistaVendite::reso()
{
    const auto v = rendibile();
    if (!v)
        return;

    DialogoReso dialogo(*v, m_op.quantitaRendibili(v->id), false, m_articolo, [this](const QString& c) { return articoloDaCodice(c); }, this);
    if (esegui(dialogo) != QDialog::Accepted || dialogo.carrello().vuoto())
        return;

    const auto esito = m_op.reso(v->id, dialogo.carrello());
    if (!esito.ok) {
        QMessageBox::warning(this, QStringLiteral("Reso"), esito.errore);
        return;
    }
    // Rimborso in contanti: si apre il cassetto
    if (dialogo.carrello().pagamenti().value(0).tipo == TipoPagamento::Contanti)
        m_op.rt().aperturaCassetto();
    if (!esito.salvata)
        QMessageBox::critical(this, QStringLiteral("Archivio locale"),
                              QStringLiteral("Reso emesso dal registratore ma NON salvato:\n%1\n\n%2\n\n"
                                             "Il rimborso al cliente va fatto lo stesso: %3 in %4.")
                                  .arg(esito.errore, testoNonSalvata(esito.daParte), euro(dialogo.carrello().totale()),
                                       nomePagamento(dialogo.carrello().pagamenti().value(0).tipo).toLower()));
    else {
        QMessageBox fatto(QMessageBox::Information, QStringLiteral("Reso"),
                          QStringLiteral("<h2>Reso emesso</h2><p>Rimborsare <b>%1</b> in %2.</p>")
                              .arg(euro(dialogo.carrello().totale()), nomePagamento(dialogo.carrello().pagamenti().value(0).tipo).toLower()),
                          QMessageBox::Ok, this);
        esegui(fatto);
    }
    emit documentoEmesso();
    aggiorna();
    if (!m_guida->isHidden()) {
        finePreparazione();
        emit finito();
    }
}

} // namespace mdr

