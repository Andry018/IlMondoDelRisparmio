#include "editorlinguette.h"

#include "comune.h"
#include "locale/archiviolocale.h"
#include "schermatalinguette.h"
#include "stile.h"
#include "tastierino.h"

#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScroller>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace mdr {

namespace {

QIcon macchia(const QColor& c, int lato = 26)
{
    QPixmap p(lato, lato);
    p.fill(c);
    return QIcon(p);
}

// Tasto colorato da toccare; quello scelto ha il bordo spesso
QPushButton* tastoColore(const QColor& c, const QString& nome, const QString& titolo, QWidget* parent)
{
    auto* b = tastoGrande({}, nome, 46, {}, parent, 12);
    b->setCheckable(true);
    b->setAccessibleName(titolo);
    b->setToolTip(titolo);
    b->setMinimumWidth(44);
    if (c.isValid())
        b->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid %2; border-radius: 8px; }"
                                        "QPushButton:checked { border: 5px solid palette(text); }")
                             .arg(c.name(), c.darker(140).name()));
    else
        b->setText(titolo);
    return b;
}

QString stileTasto(const QString& colore)
{
    const auto& c = coloriAttuali();
    const bool pieno = !colore.isEmpty();
    const QColor sfondo = pieno ? coloreTasto(colore) : c.superficieAlta;
    return QStringLiteral("QPushButton { background: %1; color: %2; border: 2px solid %3; border-radius: 8px; padding: 2px 4px; }"
                          "QPushButton:checked { border: 5px solid %4; }")
        .arg(sfondo.name(), pieno ? QStringLiteral("white") : c.testo.name(),
             pieno ? sfondo.lighter(150).name() : c.primario.name(), c.testo.name());
}

QString codiceDi(const Articolo& a)
{
    return a.codice.isEmpty() ? a.barcode.value(0) : a.codice;
}

} // namespace

// ---------------------------------------------------------------------------
// Un tasto
// ---------------------------------------------------------------------------

DialogoTasto::DialogoTasto(ArchivioLocale& archivio, const std::optional<TastoPagina>& tasto, QWidget* parent)
    : QDialog(parent)
    , m_archivio(archivio)
{
    setObjectName("dialogo_tasto");
    setWindowTitle(tasto ? QStringLiteral("Modifica il tasto") : QStringLiteral("Nuovo tasto"));
    resize(940, 660);
    auto* principale = new QVBoxLayout(this);
    m_passi = new QStackedWidget(this);
    principale->addWidget(m_passi, 1);

    // Passo 1: cosa fa
    auto* cosa = new QWidget(m_passi);
    auto* lc = new QVBoxLayout(cosa);
    lc->setContentsMargins(0, 0, 0, 0);
    auto* tipi = new QHBoxLayout;
    lc->addLayout(tipi);
    m_scelte = new QStackedWidget(cosa);
    lc->addWidget(m_scelte, 1);
    auto* gruppo = new QButtonGroup(this);
    const QStringList nomi{QStringLiteral("Funzione"), QStringLiteral("Articolo"), QStringLiteral("Reparto"), QStringLiteral("Banconota")};
    for (int i = 0; i < nomi.size(); ++i) {
        auto* b = tastoGrande(nomi[i], QStringLiteral("tasto_tipo_%1").arg(i), 60, {}, cosa, 15);
        b->setCheckable(true);
        b->setChecked(i == 0);
        gruppo->addButton(b, i);
        tipi->addWidget(b, 1);
    }
    connect(gruppo, &QButtonGroup::idClicked, this, [this](int i) {
        m_scelte->setCurrentIndex(i);
        if (i == 1)
            m_cerca->setFocus();
    });

    auto* funzioni = new QWidget(m_scelte);
    auto* gf = new QGridLayout(funzioni);
    gf->setContentsMargins(0, 0, 0, 0);
    int n = 0;
    for (const auto& a : azioniCassa()) {
        auto* b = tastoGrande(testoSuRighe(a.nome, 17), QStringLiteral("azione_%1").arg(a.chiave), 74, {}, funzioni, 12);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        gf->addWidget(b, n / 5, n % 5);
        ++n;
        connect(b, &QPushButton::clicked, this, [this, a] { scegli(TastoPagina::Tipo::Azione, a.chiave, a.scritta, a.colore); });
    }
    m_scelte->addWidget(funzioni);

    auto* articoli = new QWidget(m_scelte);
    auto* la = new QVBoxLayout(articoli);
    la->setContentsMargins(0, 0, 0, 0);
    m_cerca = new QLineEdit(articoli);
    m_cerca->setObjectName("tasto_cerca");
    m_cerca->setPlaceholderText(QStringLiteral("Passare il prodotto col lettore, oppure scrivere il nome"));
    m_cerca->setMinimumHeight(46);
    m_cerca->setFont(fontGrande(font(), 15));
    la->addWidget(m_cerca);
    m_trovati = new QListWidget(articoli);
    m_trovati->setObjectName("tasto_trovati");
    m_trovati->setFont(fontGrande(font(), 14));
    m_trovati->setFocusPolicy(Qt::NoFocus);
    m_trovati->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    QScroller::grabGesture(m_trovati->viewport(), QScroller::TouchGesture);
    la->addWidget(m_trovati, 1);
    la->addWidget(new TastieraLettere({m_cerca}, articoli, true));
    connect(m_cerca, &QLineEdit::textChanged, this, &DialogoTasto::cerca);
    auto prendi = [this](const Articolo& a) {
        scegli(TastoPagina::Tipo::Articolo, codiceDi(a), a.descrizione.simplified().left(30), QStringLiteral("verde"));
    };
    // L'Invio del lettore: l'articolo di quel codice, senza toccare l'elenco
    connect(m_cerca, &QLineEdit::returnPressed, this, [this, prendi] {
        if (const auto a = m_archivio.cerca(m_cerca->text().trimmed()))
            prendi(*a);
    });
    connect(m_trovati, &QListWidget::itemClicked, this, [this, prendi](QListWidgetItem* v) {
        if (const auto a = m_archivio.cerca(v->data(Qt::UserRole).toString()))
            prendi(*a);
    });
    m_scelte->addWidget(articoli);

    auto* reparti = new QWidget(m_scelte);
    auto* gr = new QGridLayout(reparti);
    gr->setContentsMargins(0, 0, 0, 0);
    n = 0;
    for (const auto& r : m_archivio.reparti()) {
        const QString iva = r.iva.natura.isEmpty() ? QStringLiteral("IVA %1%").arg(r.iva.basisPoints / 100.0, 0, 'f', r.iva.basisPoints % 100 ? 1 : 0)
                                                   : r.iva.natura;
        auto* b = tastoGrande(testoSuRighe(QStringLiteral("%1 %2").arg(r.numero).arg(r.descrizione), 20) + QLatin1Char('\n') + iva,
                              QStringLiteral("scegli_reparto_%1").arg(r.numero), 84, {}, reparti, 13);
        gr->addWidget(b, n / 4, n % 4);
        ++n;
        connect(b, &QPushButton::clicked, this, [this, r, iva] {
            scegli(TastoPagina::Tipo::Reparto, QString::number(r.numero), QStringLiteral("Reparto %1").arg(iva), QStringLiteral("arancio"));
        });
    }
    if (n == 0)
        gr->addWidget(nota(QStringLiteral("Nessun reparto: arrivano con la sincronizzazione dal server."), reparti), 0, 0);
    gr->setRowStretch(n / 4 + 1, 1);
    m_scelte->addWidget(reparti);

    auto* banconote = new QWidget(m_scelte);
    auto* gb = new QGridLayout(banconote);
    gb->setContentsMargins(0, 0, 0, 0);
    gb->addWidget(nota(QStringLiteral("Un tocco: il cliente ha dato quella banconota, la cassa chiude lo scontrino e dice il resto."), banconote), 0, 0, 1, 3);
    n = 0;
    for (const int euro : {5, 10, 20, 50, 100}) {
        auto* b = tastoGrande(QStringLiteral("€ %1").arg(euro), QStringLiteral("scegli_banconota_%1").arg(euro), 110, {}, banconote, 20);
        gb->addWidget(b, 1 + n / 3, n % 3);
        ++n;
        connect(b, &QPushButton::clicked, this, [this, euro] {
            scegli(TastoPagina::Tipo::Banconota, QString::number(euro * 100), QStringLiteral("€ %1").arg(euro), {});
        });
    }
    gb->setRowStretch(3, 1);
    m_scelte->addWidget(banconote);
    m_passi->addWidget(cosa);

    // Passo 2: scritta e colore
    auto* aspetto = new QWidget(m_passi);
    auto* l2 = new QVBoxLayout(aspetto);
    l2->setContentsMargins(0, 0, 0, 0);
    l2->setSpacing(10);
    auto* sopra = new QHBoxLayout;
    m_anteprima = new QPushButton(aspetto);
    m_anteprima->setObjectName("tasto_anteprima");
    m_anteprima->setProperty("icona_fissa", true);
    m_anteprima->setFocusPolicy(Qt::NoFocus);
    m_anteprima->setAutoDefault(false);
    m_anteprima->setFixedSize(230, 120);
    sopra->addWidget(m_anteprima);
    auto* destra = new QVBoxLayout;
    m_cosa = new QLabel(aspetto);
    m_cosa->setObjectName("tasto_cosa");
    m_cosa->setWordWrap(true);
    m_cosa->setFont(fontGrande(font(), 14, true));
    destra->addWidget(m_cosa, 1);
    auto* cambia = tastoGrande(QStringLiteral("Cambia cosa fa…"), QStringLiteral("tasto_cambia"), 50, {}, aspetto, 13);
    destra->addWidget(cambia);
    connect(cambia, &QPushButton::clicked, this, [this] { m_passi->setCurrentIndex(0); });
    sopra->addLayout(destra, 1);
    l2->addLayout(sopra);
    auto* riga = new QHBoxLayout;
    auto* scritta = new QLabel(QStringLiteral("Scritta"), aspetto);
    scritta->setFont(fontGrande(font(), 14));
    riga->addWidget(scritta);
    m_scritta = new QLineEdit(aspetto);
    m_scritta->setObjectName("tasto_scritta");
    m_scritta->setMaxLength(36);
    m_scritta->setMinimumHeight(48);
    m_scritta->setFont(fontGrande(font(), 16));
    riga->addWidget(m_scritta, 1);
    l2->addLayout(riga);
    auto* colori = new QHBoxLayout;
    auto* gruppoColori = new QButtonGroup(this);
    auto aggiungiColore = [&](const QColor& c, const QString& nome, const QString& titolo) {
        auto* b = tastoColore(c, QStringLiteral("tasto_colore_%1").arg(nome.isEmpty() ? QStringLiteral("tema") : nome), titolo, aspetto);
        b->setProperty("colore", nome);
        gruppoColori->addButton(b);
        colori->addWidget(b, 1);
        m_colori << b;
        connect(b, &QPushButton::clicked, this, [this, nome] {
            m_tasto.colore = nome;
            mostraAnteprima();
        });
    };
    aggiungiColore({}, {}, QStringLiteral("Normale"));
    for (const auto& c : coloriTasti())
        aggiungiColore(c.sfondo, c.nome, c.titolo);
    l2->addLayout(colori);
    l2->addStretch();
    l2->addWidget(new TastieraLettere({m_scritta}, aspetto, true));
    connect(m_scritta, &QLineEdit::textChanged, this, &DialogoTasto::mostraAnteprima);
    m_passi->addWidget(aspetto);

    auto* fondo = new QHBoxLayout;
    auto* annulla = tastoGrande(QStringLiteral("Annulla"), QStringLiteral("tasto_annulla"), 58, {}, this, 15);
    auto* ok = tastoGrande(QStringLiteral("Va bene"), QStringLiteral("tasto_ok"), 58, kVerde, this, 16);
    fondo->addWidget(annulla, 1);
    fondo->addWidget(ok, 2);
    principale->addLayout(fondo);
    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_passi, &QStackedWidget::currentChanged, ok, [ok](int passo) { ok->setVisible(passo == 1); });
    ok->setVisible(false);

    if (tasto) {
        m_tasto = *tasto;
        m_scritta->setText(tasto->testo());
        m_passi->setCurrentIndex(1);
        mostraAnteprima();
    }
}

TastoPagina DialogoTasto::tasto() const
{
    TastoPagina t = m_tasto;
    t.scritta = m_scritta->text().simplified();
    return t;
}

void DialogoTasto::scegli(TastoPagina::Tipo tipo, const QString& valore, const QString& scritta, const QString& colore)
{
    m_tasto.tipo = tipo;
    m_tasto.valore = valore;
    m_tasto.colore = colore;
    m_scritta->setText(scritta);
    m_scritta->selectAll();   // la prima lettera cambia tutta la scritta proposta
    m_passi->setCurrentIndex(1);
    m_scritta->setFocus();
    mostraAnteprima();
}

void DialogoTasto::cerca(const QString& testo)
{
    m_trovati->clear();
    const auto parole = testo.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (testo.simplified().size() < 2)
        return;
    auto aggiungi = [this](const Articolo& a) {
        auto* v = new QListWidgetItem(QStringLiteral("%1   ·   %2").arg(a.descrizione, euro(a.prezzoVendita)), m_trovati);
        v->setData(Qt::UserRole, codiceDi(a));
        v->setSizeHint(QSize(0, 46));
    };
    if (const auto a = m_archivio.cerca(testo.trimmed()))
        aggiungi(*a);
    for (const auto& a : m_archivio.cercaArticoli(parole.first(), 500)) {
        const QString tutto = a.codice + QLatin1Char(' ') + a.descrizione;
        if (!a.attivo || a.codice == testo.trimmed()
            || !std::all_of(parole.cbegin(), parole.cend(), [&](const QString& p) { return tutto.contains(p, Qt::CaseInsensitive); }))
            continue;
        aggiungi(a);
        if (m_trovati->count() >= 40)
            break;
    }
}

void DialogoTasto::mostraAnteprima()
{
    const auto t = tasto();
    m_anteprima->setStyleSheet(stileTasto(t.colore) + QStringLiteral("QPushButton { font-size: 14pt; font-weight: bold; }"));
    m_anteprima->setText(testoSuRighe(t.testo(), 16));
    for (auto* b : std::as_const(m_colori))
        b->setChecked(b->property("colore").toString() == t.colore);
    QString cosa;
    switch (t.tipo) {
    case TastoPagina::Tipo::Azione: cosa = QStringLiteral("Funzione: %1").arg(azioneCassa(t.valore) ? azioneCassa(t.valore)->nome : t.valore); break;
    case TastoPagina::Tipo::Articolo: {
        const auto a = m_archivio.cerca(t.valore);
        cosa = a ? QStringLiteral("Mette nello scontrino: %1, %2").arg(a->descrizione, euro(a->prezzoVendita))
                 : QStringLiteral("Articolo %1: non è in archivio").arg(t.valore);
        break;
    }
    case TastoPagina::Tipo::Reparto: cosa = QStringLiteral("Vende il prezzo battuto sul reparto %1").arg(t.valore); break;
    case TastoPagina::Tipo::Banconota: cosa = QStringLiteral("Il cliente paga con € %1").arg(t.valore.toInt() / 100); break;
    }
    m_cosa->setText(cosa);
}

// ---------------------------------------------------------------------------
// Le linguette
// ---------------------------------------------------------------------------

EditorLinguette::EditorLinguette(ArchivioLocale& archivio, QWidget* parent)
    : QWidget(parent)
    , m_archivio(archivio)
{
    setObjectName("editor_linguette");
    auto* colonne = new QHBoxLayout(this);
    colonne->setSpacing(12);

    // A sinistra le linguette
    auto* sinistra = new QVBoxLayout;
    colonne->addLayout(sinistra, 30);
    m_elenco = new QListWidget(this);
    m_elenco->setObjectName("linguette_elenco");
    m_elenco->setFocusPolicy(Qt::NoFocus);
    m_elenco->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_elenco->setIconSize(QSize(22, 22));
    QScroller::grabGesture(m_elenco->viewport(), QScroller::TouchGesture);
    sinistra->addWidget(m_elenco, 1);
    auto* gs = new QGridLayout;
    auto* nuovaL = tastoGrande(QStringLiteral("+ Nuova"), QStringLiteral("linguette_nuova"), 54, kVerde, this, 14);
    auto* copiaL = tastoGrande(QStringLiteral("Copia"), QStringLiteral("linguette_copia"), 54, {}, this, 14);
    copiaL->setToolTip(QStringLiteral("Una linguetta nuova con gli stessi tasti di quella scelta"));
    auto* su = tastoGrande(QStringLiteral("▲"), QStringLiteral("linguette_su"), 54, {}, this, 14);
    auto* giu = tastoGrande(QStringLiteral("▼"), QStringLiteral("linguette_giu"), 54, {}, this, 14);
    m_elimina = tastoGrande(QStringLiteral("Elimina"), QStringLiteral("linguette_elimina"), 54, {}, this, 13);
    auto* iniziali = tastoGrande(QStringLiteral("Come prima"), QStringLiteral("linguette_iniziali"), 54, {}, this, 13);
    iniziali->setToolTip(QStringLiteral("Rimette le linguette di partenza e toglie quelle aggiunte"));
    gs->addWidget(nuovaL, 0, 0);
    gs->addWidget(copiaL, 0, 1);
    gs->addWidget(su, 1, 0);
    gs->addWidget(giu, 1, 1);
    gs->addWidget(m_elimina, 2, 0);
    gs->addWidget(iniziali, 2, 1);
    sinistra->addLayout(gs);

    // A destra quella scelta
    auto* destra = new QVBoxLayout;
    destra->setSpacing(8);
    colonne->addLayout(destra, 70);
    auto* riga1 = new QHBoxLayout;
    m_nome = tastoGrande({}, QStringLiteral("linguetta_nome"), 54, {}, this, 15);
    m_nome->setToolTip(QStringLiteral("Cambia il nome"));
    riga1->addWidget(m_nome, 3);
    m_alto = tastoGrande(QStringLiteral("In alto"), QStringLiteral("linguetta_in_alto"), 54, {}, this, 13);
    m_lato = tastoGrande(QStringLiteral("Di lato"), QStringLiteral("linguetta_di_lato"), 54, {}, this, 13);
    m_visibile = tastoGrande(QStringLiteral("Si vede"), QStringLiteral("linguetta_si_vede"), 54, {}, this, 13);
    for (auto* b : {m_alto, m_lato, m_visibile}) {
        b->setCheckable(true);
        riga1->addWidget(b, 1);
    }
    destra->addLayout(riga1);
    auto* riga2 = new QHBoxLayout;
    for (int i = 0; i < coloriLinguetta().size(); ++i) {
        const QColor c = coloriLinguetta()[i];
        auto* b = tastoColore(c, QStringLiteral("linguetta_colore_%1").arg(i), QStringLiteral("Colore della linguetta"), this);
        m_colori << b;
        riga2->addWidget(b, 1);
        connect(b, &QPushButton::clicked, this, [this, c] { modifica([c](PaginaCassa& p) { p.colore = c; }); });
    }
    destra->addLayout(riga2);

    m_tasti = new QWidget(this);
    m_tasti->setObjectName("linguetta_tasti");
    auto* lt = new QVBoxLayout(m_tasti);
    lt->setContentsMargins(0, 0, 0, 0);
    m_griglia = new QGridLayout;
    m_griglia->setSpacing(6);
    lt->addLayout(m_griglia);
    destra->addWidget(m_tasti, 1);

    m_rigaPerRiga = new QWidget(this);
    auto* lp = new QHBoxLayout(m_rigaPerRiga);
    lp->setContentsMargins(0, 0, 0, 0);
    auto* scritta = new QLabel(QStringLiteral("Tasti per riga"), m_rigaPerRiga);
    lp->addWidget(scritta);
    for (const int n : {0, 2, 3, 4}) {
        auto* b = tastoGrande(n ? QString::number(n) : QStringLiteral("Automatico"), QStringLiteral("per_riga_%1").arg(n), 46, {}, m_rigaPerRiga, 13);
        b->setCheckable(true);
        b->setProperty("quanti", n);
        m_perRiga << b;
        lp->addWidget(b, 1);
        connect(b, &QPushButton::clicked, this, [this, n] { modifica([n](PaginaCassa& p) { p.perRiga = n; }); });
    }
    destra->addWidget(m_rigaPerRiga);

    m_barraTasti = new QWidget(this);
    auto* lb = new QHBoxLayout(m_barraTasti);
    lb->setContentsMargins(0, 0, 0, 0);
    auto azione = [&](const QString& testo, const QString& nome, auto fa) {
        auto* b = tastoGrande(testo, nome, 54, {}, m_barraTasti, 13);
        m_azioniTasto << b;
        lb->addWidget(b, 1);
        connect(b, &QPushButton::clicked, this, fa);
    };
    azione(QStringLiteral("Modifica tasto"), QStringLiteral("tasto_modifica"), [this] { apriTasto(m_tasto); });
    azione(QStringLiteral("◀ Prima"), QStringLiteral("tasto_prima"), [this] { spostaTasto(-1); });
    azione(QStringLiteral("Dopo ▶"), QStringLiteral("tasto_dopo"), [this] { spostaTasto(1); });
    azione(QStringLiteral("Togli tasto"), QStringLiteral("tasto_togli"), [this] {
        const int i = std::exchange(m_tasto, -1);
        modifica([i](PaginaCassa& p) { if (i >= 0 && i < p.tasti.size()) p.tasti.removeAt(i); });
    });
    destra->addWidget(m_barraTasti);
    m_messaggio = new QLabel(this);
    m_messaggio->setObjectName("linguette_messaggio");
    m_messaggio->setWordWrap(true);
    destra->addWidget(m_messaggio);

    connect(m_elenco, &QListWidget::itemClicked, this, [this](QListWidgetItem* v) { scegliPagina(v->data(Qt::UserRole).toString()); });
    connect(nuovaL, &QPushButton::clicked, this, [this] {
        if (const QString n = chiediNome(QStringLiteral("Nome della linguetta nuova"), {}); !n.isEmpty())
            nuova(n);
    });
    connect(copiaL, &QPushButton::clicked, this, &EditorLinguette::copia);
    connect(su, &QPushButton::clicked, this, [this] { sposta(-1); });
    connect(giu, &QPushButton::clicked, this, [this] { sposta(1); });
    connect(m_elimina, &QPushButton::clicked, this, &EditorLinguette::elimina);
    connect(iniziali, &QPushButton::clicked, this, [this] {
        QMessageBox m(QMessageBox::Question, QStringLiteral("Linguette"),
                      QStringLiteral("Rimettere le linguette di partenza?\nQuelle aggiunte, coi loro tasti, si cancellano."),
                      QMessageBox::Yes | QMessageBox::No, this);
        m.setDefaultButton(QMessageBox::No);
        if (esegui(m) == QMessageBox::Yes) {
            m_scelta.clear();
            m_tasto = -1;
            prova(AspettoCassa::paginePredefinite());
        }
    });
    connect(m_nome, &QPushButton::clicked, this, [this] {
        const auto* p = corrente();
        if (const QString n = p ? chiediNome(QStringLiteral("Nome della linguetta"), p->nome) : QString(); !n.isEmpty())
            modifica([n](PaginaCassa& x) { x.nome = n; });
    });
    connect(m_alto, &QPushButton::clicked, this, [this] { modifica([](PaginaCassa& p) { p.lato = false; }); });
    connect(m_lato, &QPushButton::clicked, this, [this] { modifica([](PaginaCassa& p) { p.lato = true; }); });
    connect(m_visibile, &QPushButton::clicked, this, [this] { modifica([](PaginaCassa& p) { p.visibile = !p.visibile; }); });
    aggiorna();
}

void EditorLinguette::mostra(const AspettoCassa& a)
{
    m_aspetto = a;
    m_aspetto.normalizza();
    m_messaggio->clear();
    aggiorna();
}

PaginaCassa* EditorLinguette::corrente()
{
    for (auto& p : m_aspetto.pagine)
        if (p.chiave == m_scelta)
            return &p;
    return nullptr;
}

void EditorLinguette::scegliPagina(const QString& chiave)
{
    m_scelta = chiave;
    m_tasto = -1;
    m_messaggio->clear();
    aggiorna();
}

bool EditorLinguette::prova(QList<PaginaCassa> pagine)
{
    // Le regole stanno in AspettoCassa::normalizza: se corregge la linguetta scelta, si rifiuta e si dice perché
    AspettoCassa a = m_aspetto;
    a.pagine = pagine;
    a.normalizza();
    QString nota;
    for (const auto& x : std::as_const(pagine))
        for (const auto& y : std::as_const(a.pagine))
            if (x.chiave == y.chiave && x.visibile != y.visibile) {
                if (y.visibile && x.chiave != m_scelta) {
                    nota = QStringLiteral("«%1» è tornata in vista: serve almeno un tasto Contanti.").arg(y.nome);
                    continue;
                }
                m_messaggio->setText(y.visibile
                                         ? QStringLiteral("Pagamenti deve restare: è l'unica linguetta col tasto Contanti.")
                                         : QStringLiteral("Al massimo %1 linguette in alto e %2 di lato: prima nasconderne una.")
                                               .arg(AspettoCassa::massimoInAlto).arg(AspettoCassa::massimoDiLato));
                aggiorna();
                return false;
            }
    m_aspetto = a;
    m_messaggio->setText(nota);
    aggiorna();
    emit cambiate(m_aspetto.pagine);
    return true;
}

void EditorLinguette::modifica(const std::function<void(PaginaCassa&)>& f)
{
    auto pagine = m_aspetto.pagine;
    for (auto& p : pagine)
        if (p.chiave == m_scelta) {
            f(p);
            prova(pagine);
            return;
        }
}

void EditorLinguette::nuova(const QString& nome)
{
    PaginaCassa p;
    p.chiave = m_aspetto.chiaveNuova();
    p.nome = nome;
    p.colore = coloriLinguetta()[m_aspetto.pagine.size() % coloriLinguetta().size()];
    auto pagine = m_aspetto.pagine;
    pagine << p;
    const QString prima = std::exchange(m_scelta, p.chiave);
    m_tasto = -1;
    if (!prova(pagine)) {
        m_scelta = prima;   // il messaggio resta
        aggiorna();
    }
}

void EditorLinguette::copia()
{
    const auto* da = corrente();
    if (!da)
        return;
    PaginaCassa p = *da;
    p.chiave = m_aspetto.chiaveNuova();
    p.nome = QStringLiteral("%1 2").arg(da->nome.left(18));
    p.visibile = true;
    if (da->delProgramma()) {
        p.tasti = tastiDelProgramma(da->chiave);
        p.perRiga = da->chiave == QLatin1String("pagamenti") ? 4 : 0;
        if (da->chiave == QLatin1String("reparti")) {
            // Gli stessi tasti che la pagina mostra adesso: reparti e tasti rapidi
            for (const auto& r : m_archivio.reparti()) {
                const bool scelto = m_aspetto.reparti.isEmpty() ? r.iva.natura.isEmpty() && (r.iva.basisPoints == 500 || r.iva.basisPoints == 2200)
                                                                : m_aspetto.reparti.contains(r.numero);
                if (scelto)
                    p.tasti << TastoPagina{TastoPagina::Tipo::Reparto, QString::number(r.numero), r.descrizione.left(20), QStringLiteral("arancio")};
            }
            for (const auto& t : std::as_const(m_aspetto.tastiRapidi))
                p.tasti << TastoPagina{TastoPagina::Tipo::Articolo, t.codice, t.etichetta, t.colore};
        }
    }
    auto pagine = m_aspetto.pagine;
    pagine << p;
    const QString prima = std::exchange(m_scelta, p.chiave);
    m_tasto = -1;
    if (!prova(pagine)) {
        m_scelta = prima;
        aggiorna();
    }
}

void EditorLinguette::elimina()
{
    const auto* p = corrente();
    if (!p || p->delProgramma())
        return;
    QMessageBox m(QMessageBox::Question, QStringLiteral("Linguette"),
                  QStringLiteral("Eliminare la linguetta «%1» coi suoi %2 tasti?").arg(p->nome).arg(p->tasti.size()),
                  QMessageBox::Yes | QMessageBox::No, this);
    m.setDefaultButton(QMessageBox::No);
    if (esegui(m) != QMessageBox::Yes)
        return;
    auto pagine = m_aspetto.pagine;
    pagine.removeIf([this](const PaginaCassa& x) { return x.chiave == m_scelta; });
    m_tasto = -1;
    prova(pagine);   // poi resta scelta la prima
}

void EditorLinguette::sposta(int verso)
{
    auto pagine = m_aspetto.pagine;
    for (int i = 0; i < pagine.size(); ++i) {
        if (pagine[i].chiave != m_scelta)
            continue;
        // Solo fra quelle dello stesso lato: per cambiare lato c'è il tasto
        if (const int j = i + verso; j >= 0 && j < pagine.size() && pagine[j].lato == pagine[i].lato) {
            pagine.swapItemsAt(i, j);
            prova(pagine);
        }
        return;
    }
}

void EditorLinguette::metti(int posto, const TastoPagina& t)
{
    modifica([&](PaginaCassa& p) {
        if (posto >= 0 && posto < p.tasti.size())
            p.tasti[posto] = t;
        else if (p.tasti.size() < AspettoCassa::massimoTastiPagina)
            p.tasti << t;
    });
}

void EditorLinguette::apriTasto(int posto)
{
    const auto* p = corrente();
    if (!p)
        return;
    const bool esiste = posto >= 0 && posto < p->tasti.size();
    DialogoTasto d(m_archivio, esiste ? std::optional(p->tasti[posto]) : std::nullopt, this);
    if (esegui(d) == QDialog::Accepted)
        metti(posto, d.tasto());
}

void EditorLinguette::spostaTasto(int verso)
{
    const auto* p = corrente();
    const int da = m_tasto, a = m_tasto + verso;
    if (!p || da < 0 || a < 0 || a >= p->tasti.size())
        return;
    m_tasto = a;
    modifica([da, a](PaginaCassa& x) { x.tasti.swapItemsAt(da, a); });
}

QString EditorLinguette::chiediNome(const QString& titolo, const QString& attuale)
{
    QDialog d(this);
    d.setObjectName("dialogo_nome_linguetta");
    d.setWindowTitle(titolo);
    auto* l = new QVBoxLayout(&d);
    auto* campo = new QLineEdit(attuale, &d);
    campo->setObjectName("nome_linguetta");
    campo->setMaxLength(20);
    campo->setMinimumHeight(52);
    campo->setFont(fontGrande(font(), 18));
    campo->selectAll();
    l->addWidget(campo);
    l->addWidget(new TastieraLettere({campo}, &d, true));
    auto* r = new QHBoxLayout;
    auto* no = tastoGrande(QStringLiteral("Annulla"), QStringLiteral("nome_annulla"), 58, {}, &d, 15);
    auto* ok = tastoGrande(QStringLiteral("Va bene"), QStringLiteral("nome_ok"), 58, kVerde, &d, 16);
    r->addWidget(no, 1);
    r->addWidget(ok, 2);
    l->addLayout(r);
    auto controlla = [campo, ok] { ok->setEnabled(!campo->text().trimmed().isEmpty()); };
    connect(campo, &QLineEdit::textChanged, ok, controlla);
    controlla();
    connect(no, &QPushButton::clicked, &d, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &d, &QDialog::accept);
    connect(campo, &QLineEdit::returnPressed, ok, &QPushButton::click);
    return esegui(d) == QDialog::Accepted ? campo->text().simplified() : QString();
}

void EditorLinguette::aggiorna()
{
    if (!corrente())
        m_scelta = m_aspetto.pagine.value(0).chiave;
    const auto* p = corrente();
    {
        const QSignalBlocker blocca(m_elenco);
        m_elenco->clear();
        for (const auto& x : std::as_const(m_aspetto.pagine)) {
            auto* v = new QListWidgetItem(macchia(x.visibile ? x.colore : QColor(0x90, 0x90, 0x90)),
                                          x.nome + (x.visibile ? x.lato ? QStringLiteral("  (di lato)") : QString()
                                                               : QStringLiteral("  (nascosta)")),
                                          m_elenco);
            v->setData(Qt::UserRole, x.chiave);
            v->setSizeHint(QSize(0, 46));
            if (x.chiave == m_scelta)
                m_elenco->setCurrentItem(v);
        }
    }
    while (auto* i = m_griglia->takeAt(0)) {
        if (auto* w = i->widget()) {
            w->hide();
            w->setObjectName({});
            w->deleteLater();
        }
        delete i;
    }
    if (!p)
        return;
    const bool mia = !p->delProgramma();
    m_nome->setText(QStringLiteral("%1  ✎").arg(p->nome));
    m_alto->setChecked(!p->lato);
    m_lato->setChecked(p->lato);
    m_visibile->setChecked(p->visibile);
    m_visibile->setText(p->visibile ? QStringLiteral("Si vede") : QStringLiteral("Nascosta"));
    m_elimina->setEnabled(mia);
    for (int i = 0; i < m_colori.size(); ++i)
        m_colori[i]->setChecked(coloriLinguetta()[i] == p->colore);
    for (auto* b : std::as_const(m_perRiga))
        b->setChecked(b->property("quanti").toInt() == p->perRiga);
    m_rigaPerRiga->setVisible(mia);
    m_barraTasti->setVisible(mia);

    for (int c = 0; c < 4; ++c)
        m_griglia->setColumnStretch(c, 0);
    if (!mia) {
        auto* l = nota(QStringLiteral("Questa linguetta è del programma: si può rinominare, colorare, spostare o nascondere.\n\n"
                                      "Per cambiare i tasti: «Copia» ne fa una tua con gli stessi tasti, da modificare come vuoi. "
                                      "Poi, se non serve più, questa si nasconde."),
                       m_tasti);
        l->setAlignment(Qt::AlignCenter);
        m_griglia->addWidget(l, 0, 0);
        m_griglia->setColumnStretch(0, 1);
        return;
    }
    const int colonne = p->colonne();
    const int lettere = colonne == 2 ? 22 : colonne == 3 ? 15 : 11;
    if (m_tasto >= p->tasti.size())
        m_tasto = -1;
    for (int i = 0; i <= p->tasti.size(); ++i) {
        const bool nuovo = i == p->tasti.size();
        if (nuovo && i >= AspettoCassa::massimoTastiPagina)
            break;
        auto* b = tastoGrande(nuovo ? QStringLiteral("+ Tasto") : testoSuRighe(p->tasti[i].testo(), lettere),
                              nuovo ? QStringLiteral("posto_nuovo") : QStringLiteral("posto_%1").arg(i), 50, {}, m_tasti, 13);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        if (nuovo) {
            b->setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: 2px dashed palette(mid); border-radius: 8px; }"));
            connect(b, &QPushButton::clicked, this, [this] { apriTasto(-1); });
        } else {
            b->setCheckable(true);
            b->setChecked(i == m_tasto);
            b->setStyleSheet(stileTasto(p->tasti[i].colore));
            // Un tocco lo sceglie (poi i tasti sotto), un altro lo apre
            connect(b, &QPushButton::clicked, this, [this, i] {
                if (m_tasto == i) {
                    apriTasto(i);
                    aggiorna();
                    return;
                }
                m_tasto = i;
                aggiorna();
            });
        }
        m_griglia->addWidget(b, i / colonne, i % colonne);
    }
    for (int c = 0; c < colonne; ++c)
        m_griglia->setColumnStretch(c, 1);
    for (auto* b : std::as_const(m_azioniTasto))
        b->setEnabled(m_tasto >= 0);
}

} // namespace mdr
