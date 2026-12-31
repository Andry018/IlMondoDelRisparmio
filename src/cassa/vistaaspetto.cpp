#include "vistaaspetto.h"

#include "comune.h"
#include "editorlinguette.h"
#include "locale/archiviolocale.h"
#include "stile.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace mdr {

namespace {

QIcon quadratino(const QColor& c)
{
    QPixmap p(14, 14);
    p.fill(c);
    return QIcon(p);
}

} // namespace

VistaAspetto::VistaAspetto(ArchivioLocale& archivio, AspettoCassa aspetto, QWidget* parent)
    : QWidget(parent)
    , m_archivio(archivio)
    , m_salvato(std::move(aspetto))
{
    auto* principale = new QVBoxLayout(this);
    principale->setContentsMargins(6, 0, 6, 6);
    auto* pagine = new QTabWidget(this);
    pagine->setObjectName("aspetto_pagine");
    ingrandisciLinguette(pagine);
    principale->addWidget(pagine, 1);

    // Pagina 1: colori, scritte, schermo del cliente
    auto* schermo = new QWidget(pagine);
    auto* form = new QFormLayout(schermo);
    form->setVerticalSpacing(12);
    form->setHorizontalSpacing(16);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_tema = new QComboBox(schermo);
    m_tema->setObjectName("aspetto_tema");
    for (const auto t : tuttiITemi())
        m_tema->addItem(campioneTema(t), nomeTema(t), int(t));
    // Lo stile si sceglie toccando i tasti coi colori; la casella tiene solo la scelta
    m_tema->hide();
    auto* stili = new QHBoxLayout;
    stili->setSpacing(10);
    for (int i = 0; i < m_tema->count(); ++i) {
        auto* b = tastoGrande(QStringLiteral(" ") + m_tema->itemText(i), QStringLiteral("aspetto_stile_%1").arg(i), 74, {}, schermo, 13);
        b->setIcon(m_tema->itemIcon(i));
        b->setIconSize(QSize(42, 27));
        b->setCheckable(true);
        stili->addWidget(b, 1);
        m_stili << b;
        connect(b, &QPushButton::clicked, this, [this, i] {
            m_tema->setCurrentIndex(i);
            segnaStile();   // toccato quello già scelto: resta acceso
            emit m_tema->activated(i);
        });
    }
    connect(m_tema, &QComboBox::currentIndexChanged, this, &VistaAspetto::segnaStile);
    m_testo = new QComboBox(schermo);
    m_testo->setObjectName("aspetto_testo");
    m_testo->addItem(QStringLiteral("Normale"), int(AspettoCassa::Testo::Normale));
    m_testo->addItem(QStringLiteral("Grande (+15%)"), int(AspettoCassa::Testo::Grande));
    m_testo->addItem(QStringLiteral("Molto grande (+30%)"), int(AspettoCassa::Testo::MoltoGrande));
    auto* personalizza = new QPushButton(style()->standardIcon(QStyle::SP_DesktopIcon),
                                         QStringLiteral("Personalizza la schermata della cassa…"), schermo);
    personalizza->setObjectName("aspetto_personalizza");
    personalizza->setToolTip(QStringLiteral("Pannelli, colonne, comandi, contanti fissi: si vede subito sulla cassa"));
    connect(personalizza, &QPushButton::clicked, this, &VistaAspetto::personalizza);
    m_personalizza = personalizza;
    m_schermata = new QComboBox(schermo);
    m_schermata->setObjectName("aspetto_schermata");
    m_schermata->addItem(QStringLiteral("A linguette (scontrino, pagine di tasti, tastierino)"),
                         int(AspettoCassa::Schermata::Linguette));
    m_schermata->addItem(QStringLiteral("A colonne (si sposta tutto col dito)"), int(AspettoCassa::Schermata::Colonne));
    m_schermata->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_schermata->setMinimumContentsLength(18);
    form->addRow(QStringLiteral("Colori"), stili);
    form->addRow(QStringLiteral("Schermata"), m_schermata);
    form->addRow(personalizza);
    form->addRow(QStringLiteral("Scritte della cassa"), m_testo);
    m_cliente = new QCheckBox(QStringLiteral("Schermata per il cliente sul secondo monitor"), schermo);
    m_cliente->setObjectName("aspetto_schermo_cliente");
    m_cliente->setToolTip(QStringLiteral("Righe, totale e resto su un secondo schermo rivolto al cliente"));
    m_messaggioCliente = new QLineEdit(schermo);
    m_messaggioCliente->setPlaceholderText(QStringLiteral("Messaggio quando non c'è uno scontrino"));
    form->addRow(m_cliente);
    m_blocco = new QComboBox(schermo);
    m_blocco->setObjectName("aspetto_blocco");
    m_blocco->setToolTip(QStringLiteral("Senza attività l'operatore esce: per vendere si tocca di nuovo il nome (F1). "
                                        "Gli scontrini in corso restano"));
    m_blocco->addItem(QStringLiteral("Mai"), 0);
    for (const int m : {2, 5, 10, 15, 30})
        m_blocco->addItem(QStringLiteral("Dopo %1 minuti senza attività").arg(m), m);
    form->addRow(QStringLiteral("Esci operatore"), m_blocco);
    m_pulisci = new QComboBox(schermo);
    m_pulisci->setObjectName("aspetto_pulisci");
    m_pulisci->setToolTip(QStringLiteral("Lo scontrino appena emesso, a sinistra. Il resto da dare rimane comunque in grande per un po'"));
    m_pulisci->addItem(QStringLiteral("Resta fino al prossimo prodotto"), 0);
    for (const int s : {2, 3, 5, 8, 10, 15, 20, 30, 60})
        m_pulisci->addItem(QStringLiteral("Si cancella dopo %1 secondi").arg(s), s);
    form->addRow(QStringLiteral("Scontrino emesso"), m_pulisci);
    form->addRow(QStringLiteral("Benvenuto"), m_messaggioCliente);
    connect(m_cliente, &QCheckBox::toggled, m_messaggioCliente, &QWidget::setEnabled);
    pagine->addTab(schermo, QStringLiteral("Schermo"));

    // Pagina 2: tasti rapidi
    auto* gruppoRapidi = new QWidget(pagine);
    auto* lt = new QVBoxLayout(gruppoRapidi);
    m_rapidi = new QTableWidget(0, NumeroColonne, gruppoRapidi);
    m_rapidi->setObjectName("aspetto_tasti_rapidi");
    m_rapidi->setToolTip(QStringLiteral("Un numero digitato prima del tasto è la quantità. Il prezzo serve solo se "
                                        "l'articolo non è in archivio (articolo libero al 22%). Pagine diverse = linguette in cassa."));
    m_rapidi->setHorizontalHeaderLabels({QStringLiteral("Scritta sul tasto"), QStringLiteral("Codice o barcode"),
                                         QStringLiteral("Articolo"), QStringLiteral("Colore"),
                                         QStringLiteral("Prezzo se manca"), QStringLiteral("Pagina")});
    m_rapidi->verticalHeader()->hide();
    m_rapidi->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rapidi->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rapidi->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_rapidi->horizontalHeader()->setSectionResizeMode(Articolo, QHeaderView::Stretch);
    lt->addWidget(m_rapidi, 1);
    auto* barra = new QHBoxLayout;
    auto* aggiungi = new QPushButton(style()->standardIcon(QStyle::SP_FileIcon), QStringLiteral("Aggiungi"), gruppoRapidi);
    aggiungi->setObjectName("aspetto_aggiungi");
    auto* togli = new QPushButton(style()->standardIcon(QStyle::SP_TrashIcon), QStringLiteral("Togli"), gruppoRapidi);
    auto* su = new QPushButton(QStringLiteral("▲"), gruppoRapidi);
    su->setToolTip(QStringLiteral("Sposta prima"));
    auto* giu = new QPushButton(QStringLiteral("▼"), gruppoRapidi);
    giu->setToolTip(QStringLiteral("Sposta dopo"));
    auto* shopper = new QPushButton(QStringLiteral("Rimetti lo shopper"), gruppoRapidi);
    shopper->setToolTip(QStringLiteral("Rimette il tasto shopper da 0,10"));
    for (auto* b : {su, giu})
        b->setMinimumWidth(64);
    for (auto* b : {aggiungi, togli, su, giu})
        barra->addWidget(b);
    barra->addStretch();
    barra->addWidget(shopper);
    lt->addLayout(barra);
    lt->addWidget(nota(QStringLiteral("Toccare due volte una casella per scriverci. Fino a %1 pagine da %2 tasti: pagine diverse, linguette diverse in cassa.")
                           .arg(AspettoCassa::massimoPagine).arg(AspettoCassa::massimoTastiPerPagina), gruppoRapidi));
    pagine->addTab(gruppoRapidi, QStringLiteral("Tasti rapidi"));

    // Pagina 3: tasti reparto
    auto* gruppoReparti = new QWidget(pagine);
    auto* lr = new QVBoxLayout(gruppoReparti);
    lr->addWidget(nota(QStringLiteral("I tasti per vendere un articolo libero (prezzo + reparto). Toccare quelli da mettere in cassa: "
                                      "nessuno spuntato = i reparti al 22%, al 10% e al 5%."), gruppoReparti));
    m_reparti = new QListWidget(gruppoReparti);
    m_reparti->setObjectName("aspetto_reparti");
    m_reparti->setFocusPolicy(Qt::NoFocus);
    m_reparti->setSelectionMode(QAbstractItemView::NoSelection);
    m_reparti->setSpacing(4);
    m_reparti->setStyleSheet(QStringLiteral("QListView::indicator { width: 28px; height: 28px; } QListView::item { padding: 8px; min-height: 36px; }"));
    lr->addWidget(m_reparti, 1);
    pagine->addTab(gruppoReparti, QStringLiteral("Tasti reparto"));
    // Basta toccare la riga: la spunta la mette questa, non il quadratino da solo (vedi mostra)
    connect(m_reparti, &QListWidget::itemClicked, this, [](QListWidgetItem* item) {
        if (item->data(Qt::UserRole).isValid())
            item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });
    // Pagina 4: linguette della schermata di vendita. Vale subito, senza Salva
    m_linguette = new EditorLinguette(archivio, pagine);
    pagine->addTab(m_linguette, QStringLiteral("Linguette"));
    connect(m_linguette, &EditorLinguette::cambiate, this, [this](const QList<PaginaCassa>& p) {
        m_salvato.pagine = p;
        emit aspettoCambiato(m_salvato);
        m_stato->setText(QStringLiteral("Fatto: la cassa è già cambiata."));
    });
    for (auto* pagina : {schermo, gruppoRapidi, gruppoReparti, static_cast<QWidget*>(m_linguette)})
        ingrandisciPagina(pagina);

    // In fondo: stato e pulsanti
    auto* fondo = new QHBoxLayout;
    m_stato = new QLabel(this);
    m_stato->setObjectName("aspetto_stato");
    m_stato->setFont(fontGrande(font(), 13, true));
    m_stato->setWordWrap(true);
    fondo->addWidget(m_stato, 1);
    auto* ripristina = tastoGrande(QStringLiteral("Valori iniziali"), QStringLiteral("aspetto_iniziali"), 58, {}, this, 13);
    ripristina->setToolTip(QStringLiteral("Aspetto di partenza della cassa (non salva finché non si preme Salva)"));
    auto* annulla = tastoGrande(QStringLiteral("Annulla modifiche"), QStringLiteral("aspetto_annulla"), 58, {}, this, 13);
    auto* salva = tastoGrande(QStringLiteral("Salva"), QStringLiteral("aspetto_salva"), 58, kVerde, this, 16);
    salva->setMinimumWidth(220);
    for (auto* b : {ripristina, annulla, salva})
        fondo->addWidget(b);
    principale->addLayout(fondo);
    // Le linguette valgono subito: lì "Salva" farebbe solo venire il dubbio
    connect(pagine, &QTabWidget::currentChanged, this, [=, this](int i) {
        for (auto* b : {ripristina, annulla, salva})
            b->setVisible(pagine->widget(i) != m_linguette);
    });

    connect(aggiungi, &QPushButton::clicked, this, [this] {
        if (m_rapidi->rowCount() >= AspettoCassa::massimoTastiRapidi) {
            m_stato->setText(QStringLiteral("Al massimo %1 tasti rapidi.").arg(AspettoCassa::massimoTastiRapidi));
            return;
        }
        // Il tasto nuovo va nella stessa pagina della riga scelta
        TastoRapido nuovo;
        if (const int r = m_rapidi->currentRow(); r >= 0)
            nuovo.pagina = m_rapidi->item(r, Pagina)->text().trimmed();
        aggiungiRiga(nuovo);
        m_rapidi->setCurrentCell(m_rapidi->rowCount() - 1, Etichetta);
        m_rapidi->editItem(m_rapidi->item(m_rapidi->rowCount() - 1, Etichetta));
    });
    connect(togli, &QPushButton::clicked, this, [this] {
        if (const int r = m_rapidi->currentRow(); r >= 0)
            m_rapidi->removeRow(r);
    });
    connect(su, &QPushButton::clicked, this, [this] { sposta(-1); });
    connect(giu, &QPushButton::clicked, this, [this] { sposta(1); });
    connect(shopper, &QPushButton::clicked, this, [this] {
        auto a = aspettoScelto();
        for (const auto& t : AspettoCassa::predefiniti())
            if (std::none_of(a.tastiRapidi.cbegin(), a.tastiRapidi.cend(), [&](const TastoRapido& x) { return x.codice == t.codice; })
                && m_rapidi->rowCount() < AspettoCassa::massimoTastiRapidi)
                aggiungiRiga(t);
    });
    connect(m_rapidi, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (item->column() == Codice || item->column() == Prezzo)
            controllaRiga(item->row());
    });
    connect(ripristina, &QPushButton::clicked, this, [this] {
        const auto salvato = m_salvato;
        AspettoCassa iniziale;
        iniziale.pagine = salvato.pagine;   // le linguette hanno il loro "Come prima"
        mostra(iniziale);
        m_salvato = salvato;
        m_stato->setText(QStringLiteral("Valori iniziali: premere Salva per usarli."));
    });
    connect(annulla, &QPushButton::clicked, this, [this] { mostra(m_salvato); });
    // Lo stile si vede appena scelto, senza Salva (gli altri campi restano da salvare)
    connect(m_tema, &QComboBox::activated, this, [this] {
        m_salvato.tema = AspettoCassa::Tema(m_tema->currentData().toInt());
        emit aspettoCambiato(m_salvato);
        m_stato->setText(QStringLiteral("Stile: %1.").arg(nomeTema(m_salvato.tema)));
    });
    connect(salva, &QPushButton::clicked, this, &VistaAspetto::salva);

    mostra(m_salvato);
}

void VistaAspetto::segnaStile()
{
    for (int i = 0; i < m_stili.size(); ++i)
        m_stili[i]->setChecked(i == m_tema->currentIndex());
}

void VistaAspetto::mostra(const AspettoCassa& a)
{
    m_salvato = a;
    m_tema->setCurrentIndex(std::max(0, m_tema->findData(int(a.tema))));
    segnaStile();
    m_testo->setCurrentIndex(std::max(0, m_testo->findData(int(a.testo))));
    m_schermata->setCurrentIndex(std::max(0, m_schermata->findData(int(a.schermata))));
    // Si trascina solo la schermata a colonne: quella a linguette ha i posti fissi
    m_personalizza->setVisible(a.schermata == AspettoCassa::Schermata::Colonne);
    m_cliente->setChecked(a.schermoCliente);
    m_blocco->setCurrentIndex(std::max(0, m_blocco->findData(a.bloccoMinuti)));
    m_pulisci->setCurrentIndex(std::max(0, m_pulisci->findData(a.pulisciEmesso)));
    m_messaggioCliente->setText(a.messaggioCliente);
    m_messaggioCliente->setEnabled(a.schermoCliente);

    m_reparti->clear();
    for (const auto& r : m_archivio.reparti()) {
        const QString iva = r.iva.natura.isEmpty() ? QStringLiteral("IVA %1%").arg(r.iva.basisPoints / 100.0, 0, 'f',
                                                                                 r.iva.basisPoints % 100 ? 1 : 0)
                                                   : r.iva.natura;
        auto* item = new QListWidgetItem(QStringLiteral("%1 — %2 (%3)").arg(r.numero).arg(r.descrizione, iva), m_reparti);
        item->setData(Qt::UserRole, r.numero);
        item->setFlags(Qt::ItemIsEnabled);
        item->setCheckState(a.reparti.contains(r.numero) ? Qt::Checked : Qt::Unchecked);
    }
    if (m_reparti->count() == 0)
        new QListWidgetItem(QStringLiteral("Nessun reparto: arrivano con la sincronizzazione dal server."), m_reparti);

    m_rapidi->setRowCount(0);
    for (const auto& t : a.tastiRapidi)
        aggiungiRiga(t);
    m_linguette->mostra(a);
    m_stato->clear();
}

void VistaAspetto::aggiungiRiga(const TastoRapido& t)
{
    const QSignalBlocker blocca(m_rapidi);
    const int r = m_rapidi->rowCount();
    m_rapidi->insertRow(r);
    m_rapidi->setItem(r, Etichetta, new QTableWidgetItem(t.etichetta));
    m_rapidi->setItem(r, Codice, new QTableWidgetItem(t.codice));
    auto* articolo = new QTableWidgetItem;
    articolo->setFlags(articolo->flags() & ~Qt::ItemIsEditable);
    m_rapidi->setItem(r, Articolo, articolo);
    m_rapidi->setItem(r, Prezzo, new QTableWidgetItem(t.prezzoSeManca ? t.prezzoSeManca->toString() : QString()));
    m_rapidi->item(r, Prezzo)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_rapidi->setItem(r, Pagina, new QTableWidgetItem(t.pagina));
    m_rapidi->item(r, Pagina)->setToolTip(QStringLiteral("Vuota = la prima pagina (\"Rapidi\")"));
    auto* colore = new QComboBox(m_rapidi);
    for (const auto& c : coloriTasti())
        colore->addItem(quadratino(c.sfondo), c.titolo, c.nome);
    colore->setCurrentIndex(std::max(0, colore->findData(t.colore)));
    m_rapidi->setCellWidget(r, Colore, colore);
    controllaRiga(r);
}

void VistaAspetto::controllaRiga(int riga)
{
    const QSignalBlocker blocca(m_rapidi);
    const QString codice = m_rapidi->item(riga, Codice)->text().trimmed();
    auto* articolo = m_rapidi->item(riga, Articolo);
    const auto a = codice.isEmpty() ? std::nullopt : m_archivio.cerca(codice);
    const QString prezzo = m_rapidi->item(riga, Prezzo)->text().trimmed();
    const bool prezzoOk = prezzo.isEmpty() || (Money::parse(prezzo) && *Money::parse(prezzo) > Money());
    m_rapidi->item(riga, Prezzo)->setForeground(prezzoOk ? palette().text() : QBrush(coloriAttuali().pericolo));
    if (codice.isEmpty()) {
        articolo->setText(QStringLiteral("(manca il codice)"));
        articolo->setForeground(QBrush(coloriAttuali().pericolo));
    } else if (a) {
        articolo->setText(QStringLiteral("%1 — € %2").arg(a->descrizione, a->prezzoVendita.toString()));
        articolo->setForeground(palette().text());
        // Scritta vuota: si propone la descrizione dell'articolo
        if (m_rapidi->item(riga, Etichetta)->text().trimmed().isEmpty())
            m_rapidi->item(riga, Etichetta)->setText(a->descrizione.left(18));
    } else {
        articolo->setText(prezzo.isEmpty() ? QStringLiteral("non in archivio") : QStringLiteral("non in archivio: articolo libero"));
        articolo->setForeground(prezzo.isEmpty() ? QBrush(coloriAttuali().pericolo) : QBrush(coloriAttuali().avviso));
    }
}

void VistaAspetto::sposta(int verso)
{
    const int r = m_rapidi->currentRow();
    const int dest = r + verso;
    if (r < 0 || dest < 0 || dest >= m_rapidi->rowCount())
        return;
    // aspettoScelto salta le righe senza codice: si sposta sui dati della tabella
    QList<TastoRapido> righe;
    for (int i = 0; i < m_rapidi->rowCount(); ++i)
        righe << tastoDellaRiga(i);
    righe.swapItemsAt(r, dest);
    m_rapidi->setRowCount(0);
    for (const auto& t : righe)
        aggiungiRiga(t);
    m_rapidi->setCurrentCell(dest, Etichetta);
}

AspettoCassa VistaAspetto::aspettoScelto() const
{
    // La disposizione (pannelli, comandi, colonne) si cambia da "Personalizza": resta quella salvata
    AspettoCassa a = m_salvato;
    a.reparti.clear();
    a.tema = AspettoCassa::Tema(m_tema->currentData().toInt());
    a.testo = AspettoCassa::Testo(m_testo->currentData().toInt());
    a.schermata = AspettoCassa::Schermata(m_schermata->currentData().toInt());
    a.schermoCliente = m_cliente->isChecked();
    a.bloccoMinuti = m_blocco->currentData().toInt();
    a.pulisciEmesso = m_pulisci->currentData().toInt();
    a.messaggioCliente = m_messaggioCliente->text().trimmed().isEmpty() ? AspettoCassa{}.messaggioCliente
                                                                        : m_messaggioCliente->text().trimmed();
    for (int i = 0; i < m_reparti->count(); ++i)
        if (const auto* item = m_reparti->item(i); item->checkState() == Qt::Checked)
            a.reparti << item->data(Qt::UserRole).toInt();
    a.tastiRapidi.clear();
    for (int i = 0; i < m_rapidi->rowCount(); ++i) {
        TastoRapido t = tastoDellaRiga(i);
        t.etichetta = t.etichetta.trimmed();
        t.codice = t.codice.trimmed();
        if (!t.codice.isEmpty())
            a.tastiRapidi << t;
    }
    return a;
}

TastoRapido VistaAspetto::tastoDellaRiga(int i) const
{
    TastoRapido t;
    t.etichetta = m_rapidi->item(i, Etichetta)->text();
    t.codice = m_rapidi->item(i, Codice)->text();
    t.colore = qobject_cast<QComboBox*>(m_rapidi->cellWidget(i, Colore))->currentData().toString();
    if (const auto p = Money::parse(m_rapidi->item(i, Prezzo)->text()); p && *p > Money())
        t.prezzoSeManca = p;
    t.pagina = m_rapidi->item(i, Pagina)->text().trimmed();
    return t;
}

void VistaAspetto::salva()
{
    for (int i = 0; i < m_rapidi->rowCount(); ++i) {
        const QString prezzo = m_rapidi->item(i, Prezzo)->text().trimmed();
        if (!prezzo.isEmpty() && !(Money::parse(prezzo) && *Money::parse(prezzo) > Money())) {
            m_rapidi->setCurrentCell(i, Prezzo);
            QMessageBox::warning(this, QStringLiteral("Tasti rapidi"), QStringLiteral("Prezzo non valido nella riga %1.").arg(i + 1));
            return;
        }
    }
    const auto scelto = aspettoScelto();
    const auto pagine = scelto.pagineRapidi();
    if (pagine.size() > AspettoCassa::massimoPagine) {
        QMessageBox::warning(this, QStringLiteral("Tasti rapidi"),
                             QStringLiteral("Al massimo %1 pagine di tasti rapidi (ora sono %2).")
                                 .arg(AspettoCassa::massimoPagine).arg(pagine.size()));
        return;
    }
    for (const auto& p : pagine) {
        if (const int n = scelto.tastiDellaPagina(p).size(); n > AspettoCassa::massimoTastiPerPagina) {
            QMessageBox::warning(this, QStringLiteral("Tasti rapidi"),
                                 QStringLiteral("La pagina \"%1\" ha %2 tasti: al massimo %3 per pagina.")
                                     .arg(p).arg(n).arg(AspettoCassa::massimoTastiPerPagina));
            return;
        }
    }
    m_salvato = scelto;
    m_personalizza->setVisible(scelto.schermata == AspettoCassa::Schermata::Colonne);
    emit aspettoCambiato(m_salvato);
    m_stato->setText(QStringLiteral("Salvato: la cassa usa già il nuovo aspetto."));
}

} // namespace mdr
