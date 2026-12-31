#include "schermatalinguette.h"

#include "comune.h"
#include "stile.h"

#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace mdr {

QString carattereScontrino()
{
    static const QString nome = QFontDatabase::hasFamily(QStringLiteral("Consolas"))
                                    ? QStringLiteral("Consolas")
                                    : QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    return nome;
}

namespace {

QString nomeIva(const AliquotaIva& iva)
{
    if (iva.basisPoints == 0)
        return iva.natura.isEmpty() ? QStringLiteral("0%") : iva.natura;
    return iva.basisPoints % 100 == 0 ? QStringLiteral("%1%").arg(iva.basisPoints / 100)
                                      : QStringLiteral("%1,%2%").arg(iva.basisPoints / 100).arg(iva.basisPoints % 100, 2, 10, QLatin1Char('0'));
}

// Uno spazio davanti a ogni riga: la scritta non sta attaccata all'icona
QString staccato(QString testo)
{
    return QLatin1Char(' ') + testo.replace(QLatin1Char('\n'), QLatin1String("\n "));
}

QString rigaConto(const QString& a, const QString& b, bool forte = false)
{
    const QString testo = QStringLiteral("<tr><td>%1</td><td align='right'>%2</td></tr>");
    return forte ? testo.arg(QStringLiteral("<b>%1</b>").arg(a), QStringLiteral("<b>%1</b>").arg(b)) : testo.arg(a, b);
}

} // namespace

QString testoSuRighe(const QString& testo, int lettere)
{
    QStringList righe;
    for (QString parola : testo.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (parola.size() > lettere)
            parola = parola.left(lettere - 1) + QStringLiteral("…");
        if (!righe.isEmpty() && righe.last().size() + 1 + parola.size() <= lettere)
            righe.last() += QLatin1Char(' ') + parola;
        else
            righe << parola;
    }
    if (righe.size() > 3) {
        righe.resize(3);
        righe.last() = righe.last().left(lettere - 1) + QStringLiteral("…");
    }
    return righe.join(QLatin1Char('\n'));
}

// ---------------------------------------------------------------------------
// Linguetta
// ---------------------------------------------------------------------------

Linguetta::Linguetta(const QString& testo, const QColor& colore, bool verticale, QWidget* parent)
    : QPushButton(testo, parent)
{
    setCheckable(true);
    setFocusPolicy(Qt::NoFocus);
    setProperty("icona_fissa", true);
    imposta(testo, colore, verticale);
}

void Linguetta::imposta(const QString& testo, const QColor& colore, bool verticale)
{
    setText(testo);
    m_colore = colore;
    m_verticale = verticale;
    setSizePolicy(verticale ? QSizePolicy::Fixed : QSizePolicy::Expanding,
                  verticale ? QSizePolicy::Expanding : QSizePolicy::Fixed);
}

QSize Linguetta::sizeHint() const
{
    const QFontMetrics fm(font());
    const QSize s(fm.horizontalAdvance(text()) + 24, std::max(40, fm.height() + 20));
    return m_verticale ? s.transposed() : s;
}

QSize Linguetta::minimumSizeHint() const
{
    const QSize s = sizeHint();
    return m_verticale ? QSize(s.width(), std::min(s.height() - 18, 62)) : QSize(std::min(s.width(), 90), s.height());
}

void Linguetta::paintEvent(QPaintEvent*)
{
    const auto& c = coloriAttuali();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    // Si disegna sempre in orizzontale; quella di lato è girata di un quarto
    QSize s = size();
    if (m_verticale) {
        p.translate(width(), 0);
        p.rotate(90);
        s.transpose();
    }
    const bool aperta = isChecked();
    const QRectF r(1, aperta ? 1 : 5, s.width() - 2, s.height());
    QPainterPath forma;
    forma.moveTo(r.left(), r.bottom() + 2);
    forma.lineTo(r.left(), r.top() + 8);
    forma.quadTo(r.left(), r.top(), r.left() + 8, r.top());
    forma.lineTo(r.right() - 8, r.top());
    forma.quadTo(r.right(), r.top(), r.right(), r.top() + 8);
    forma.lineTo(r.right(), r.bottom() + 2);
    p.setPen(QPen(aperta ? c.primario : c.bordo, aperta ? 2 : 1));
    p.setBrush(aperta ? c.superficie : isDown() ? c.primarioTenue : c.superficieAlta);
    p.drawPath(forma);
    // Riga del colore della pagina, il testo resta quello del tema (si legge con ogni stile)
    p.setPen(Qt::NoPen);
    p.setBrush(m_colore);
    p.drawRoundedRect(QRectF(r.left() + 10, r.top() + 4, r.width() - 20, 4), 2, 2);
    QFont f = font();
    f.setBold(aperta);
    const int posto = s.width() - 8;
    while (f.pointSize() > 8 && QFontMetrics(f).horizontalAdvance(text()) > posto)
        f.setPointSize(f.pointSize() - 1);
    p.setFont(f);
    p.setPen(aperta ? c.testo : c.testoSecondario);
    p.drawText(QRectF(0, r.top() + 6, s.width(), s.height() - r.top() - 6), Qt::AlignCenter,
               QFontMetrics(f).elidedText(text(), Qt::ElideRight, posto));
}

// ---------------------------------------------------------------------------
// Schermata
// ---------------------------------------------------------------------------

SchermataLinguette::SchermataLinguette(QWidget* parent)
    : QWidget(parent)
{
    setObjectName("schermata_linguette");
    auto* colonne = new QHBoxLayout(this);
    colonne->setContentsMargins(0, 0, 0, 0);
    colonne->setSpacing(8);

    // --- Sinistra: riquadro e scontrino ---
    auto* sinistra = new QVBoxLayout;
    sinistra->setSpacing(6);
    colonne->addLayout(sinistra, 42);

    m_riquadro = new QFrame(this);
    m_riquadro->setObjectName("riquadro_cassa");
    auto* lr = new QGridLayout(m_riquadro);
    lr->setContentsMargins(12, 6, 12, 8);
    lr->setVerticalSpacing(0);
    auto etichetta = [this](const char* nome, Qt::Alignment dove = Qt::AlignLeft) {
        auto* l = new QLabel(m_riquadro);
        l->setObjectName(QLatin1String(nome));
        l->setAlignment(dove | Qt::AlignVCenter);
        return l;
    };
    m_titolo = etichetta("riquadro_titolo");
    m_importo = etichetta("riquadro_importo", Qt::AlignRight);
    m_titoloPezzi = etichetta("riquadro_titolo_pezzi");
    m_titoloPezzi->setText(QStringLiteral("PEZZI"));
    m_titoloTotale = etichetta("riquadro_titolo_totale", Qt::AlignRight);
    m_titoloTotale->setText(QStringLiteral("TOTALE"));
    m_pezzi = etichetta("riquadro_pezzi");
    m_totale = etichetta("riquadro_totale_scontrino", Qt::AlignRight);
    lr->addWidget(m_titolo, 0, 0, 1, 2);
    lr->addWidget(m_importo, 1, 0, 1, 2);
    lr->addWidget(m_titoloPezzi, 2, 0);
    lr->addWidget(m_titoloTotale, 2, 1);
    lr->addWidget(m_pezzi, 3, 0);
    lr->addWidget(m_totale, 3, 1);
    sinistra->addWidget(m_riquadro);

    m_carta = new QFrame(this);
    m_carta->setObjectName("carta_scontrino");
    auto* lc = new QVBoxLayout(m_carta);
    lc->setContentsMargins(4, 4, 4, 4);
    m_foglio = new QStackedWidget(m_carta);
    lc->addWidget(m_foglio);
    auto* inCorso = new QWidget(m_foglio);
    m_postoRighe = new QVBoxLayout(inCorso);
    m_postoRighe->setContentsMargins(0, 0, 0, 0);
    m_postoRighe->setSpacing(0);
    m_conto = new QLabel(inCorso);
    m_conto->setObjectName("conto_scontrino");
    m_conto->setTextFormat(Qt::RichText);
    m_postoRighe->addWidget(m_conto);
    m_foglio->addWidget(inCorso);
    m_emesso = new QTextEdit(m_foglio);
    m_emesso->setObjectName("scontrino_emesso");
    m_emesso->setReadOnly(true);
    m_emesso->setFocusPolicy(Qt::NoFocus);
    m_emesso->setFrameShape(QFrame::NoFrame);
    m_emesso->setLineWrapMode(QTextEdit::NoWrap);   // le righe sono già larghe quanto la carta
    m_emesso->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_foglio->addWidget(m_emesso);
    sinistra->addWidget(m_carta, 1);
    m_sottoScontrino = new QVBoxLayout;
    m_sottoScontrino->setSpacing(4);
    sinistra->addLayout(m_sottoScontrino);

    // --- Destra, sopra: pagine con le linguette in alto e sul lato ---
    auto* destra = new QVBoxLayout;
    destra->setSpacing(8);
    colonne->addLayout(destra, 58);
    auto* raccoglitore = new QGridLayout;
    raccoglitore->setSpacing(0);
    m_sopra = new QHBoxLayout;
    m_sopra->setContentsMargins(8, 0, 8, 0);
    m_sopra->setSpacing(4);
    m_lato = new QVBoxLayout;
    m_lato->setContentsMargins(0, 8, 0, 8);
    m_lato->setSpacing(4);
    m_cornice = new QFrame(this);
    m_cornice->setObjectName("cornice_pagine");
    auto* lp = new QVBoxLayout(m_cornice);
    lp->setContentsMargins(8, 8, 8, 8);
    m_pila = new QStackedWidget(m_cornice);
    lp->addWidget(m_pila);
    raccoglitore->addLayout(m_sopra, 0, 0);
    raccoglitore->addWidget(m_cornice, 1, 0);
    raccoglitore->addLayout(m_lato, 1, 1);
    raccoglitore->setColumnStretch(0, 1);
    raccoglitore->setRowStretch(1, 1);
    destra->addLayout(raccoglitore, 13);

    auto griglia = [this](const QString& pagina, int colonneTasti, const QList<QPushButton*>& tasti) {
        auto* g = new QGridLayout;
        g->setSpacing(6);
        for (int i = 0; i < tasti.size(); ++i)
            if (tasti[i])
                g->addWidget(tasti[i], i / colonneTasti, i % colonneTasti);
        for (int c = 0; c < colonneTasti; ++c)
            g->setColumnStretch(c, 1);
        m_postiPagina[pagina]->addLayout(g, 1);
    };
    // Nome, colore e posto delle linguette stanno nell'aspetto (paginePredefinite): vedi aggiornaPagine

    aggiungiPagina(QStringLiteral("pagamenti"));
    auto taglio = [this](int centesimi) {
        auto* b = tasto(QStringLiteral("banconota_%1").arg(centesimi), QStringLiteral("€ %1").arg(centesimi / 100),
                        QStringLiteral("contanti"), Tinta::Arancio, 15);
        b->disconnect(this);
        b->setToolTip(QStringLiteral("Il cliente dà %1 euro in contanti").arg(centesimi / 100));
        connect(b, &QPushButton::clicked, this, [this, centesimi] { emit banconota(centesimi); });
        m_banconote.insert(centesimi, b);
        return b;
    };
    griglia(QStringLiteral("pagamenti"), 4,
            {tasto("contanti", QStringLiteral("Contanti\nF5"), "contanti", Tinta::Verde, 13),
             tasto("carta", QStringLiteral("Carta /\nBancomat"), "carta", Tinta::Blu, 13),
             taglio(500), taglio(1000),
             tasto("reso", QStringLiteral("Reso /\ncambio"), "resi", Tinta::Arancio, 13),
             tasto("non_riscosso", QStringLiteral("Non\nriscosso"), "pagamenti", Tinta::Normale),
             taglio(2000), taglio(5000),
             tasto("sconto", QStringLiteral("Sconto\nF3"), "sconto", Tinta::Normale),
             tasto("codice_fiscale", QStringLiteral("Codice\nfiscale"), "codice_fiscale", Tinta::Normale),
             taglio(10000),
             tasto("annulla", QStringLiteral("Annulla\nF8"), "annulla", Tinta::Rosso)});
    aggiungiPagina(QStringLiteral("reparti"));
    // Tanti tasti: la pagina scorre, non allunga la finestra oltre i 768 punti
    m_scorriReparti = new QScrollArea(this);
    m_scorriReparti->setWidgetResizable(true);
    m_scorriReparti->setFrameShape(QFrame::NoFrame);
    m_scorriReparti->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scorriReparti->viewport()->setAutoFillBackground(false);
    m_postiPagina[QStringLiteral("reparti")]->addWidget(m_scorriReparti);

    aggiungiPagina(QStringLiteral("scontrino"));
    griglia(QStringLiteral("scontrino"), 3,
            {tasto("quantita_riga", QStringLiteral("Quantità\nF9"), "quantita", Tinta::Normale),
             tasto("storna", QStringLiteral("Storna riga\nF4"), "storna", Tinta::Normale),
             tasto("sconto_riga", QStringLiteral("Sconto\nF3"), "sconto", Tinta::Normale),
             tasto("articolo_libero", QStringLiteral("Articolo\nlibero F2"), "articolo_libero", Tinta::Normale),
             tasto("verifica_prezzo", QStringLiteral("Verifica\nprezzo F12"), "verifica_prezzo", Tinta::Normale),
             tasto("lotteria", QStringLiteral("Codice\nlotteria"), "promozioni", Tinta::Normale)});
    aggiungiPagina(QStringLiteral("cassa"));
    // Apri cassetto è già fra i tasti sempre in vista, accanto al tastierino
    griglia(QStringLiteral("cassa"), 2,
            {tasto("fondo_cassa", QStringLiteral("Fondo cassa"), "contanti", Tinta::Verde),
             tasto("prelievo", QStringLiteral("Prelievo"), "cassetto", Tinta::Normale),
             tasto("rapporto_cassa", QStringLiteral("Rapporto\ndi cassa"), "elenco", Tinta::Normale),
             tasto("ristampa", QStringLiteral("Ristampa\nultimo scontrino"), "ristampa", Tinta::Normale),
             tasto("operatore_cassa", QStringLiteral("Cambia operatore\nF1"), "operatore", Tinta::Normale),
             tasto("chiusura_z", QStringLiteral("Chiusura Z\nF10"), "chiusure", Tinta::Arancio)});
    aggiungiPagina(QStringLiteral("fattura"));
    auto* spiega = new QLabel(QStringLiteral("Prima si incassa e si stampa lo scontrino, poi si fa la fattura: "
                                             "articoli e importi sono quelli dello scontrino."), this);
    spiega->setObjectName("fattura_spiega");
    spiega->setWordWrap(true);
    m_postiPagina[QStringLiteral("fattura")]->addWidget(spiega);
    griglia(QStringLiteral("fattura"), 2,
            {tasto("fattura_ultimo", QStringLiteral("Fattura\nultimo scontrino"), "fatture", Tinta::Verde, 13),
             tasto("fattura_altro", QStringLiteral("Fattura di un\naltro scontrino"), "fatture", Tinta::Normale, 13)});
    aggiungiPagina(QStringLiteral("sistema"));
    griglia(QStringLiteral("sistema"), 2,
            {tasto("aspetto", QStringLiteral("Stile e aspetto"), "aspetto", Tinta::Normale),
             tasto("guida", QStringLiteral("Guida dei tasti"), "elenco", Tinta::Normale)});
    m_postoGiornale = new QVBoxLayout;
    m_postiPagina[QStringLiteral("sistema")]->addLayout(m_postoGiornale, 2);

    // --- Destra, sotto: campo del lettore, tasti di sempre e tastierino ---
    m_postoCodice = new QVBoxLayout;
    destra->addLayout(m_postoCodice);
    auto* sotto = new QHBoxLayout;
    sotto->setSpacing(10);
    destra->addLayout(sotto, 10);
    auto* fila = new QVBoxLayout;
    fila->setSpacing(6);
    fila->addWidget(tasto("cassetto", QStringLiteral("Apri cassetto"), "cassetto", Tinta::Normale, 12));
    m_shopper = tasto("shopper", QStringLiteral("Shopper"), "shopper", Tinta::Arancio, 12);
    fila->addWidget(m_shopper);
    fila->addWidget(tasto("cerca", QStringLiteral("Cerca articolo"), "cerca", Tinta::Normale, 12));
    sotto->addLayout(fila, 3);
    m_postoTastierino = new QVBoxLayout;
    sotto->addLayout(m_postoTastierino, 8);

    aggiornaPagine(AspettoCassa::paginePredefinite());
}

QWidget* SchermataLinguette::aggiungiPagina(const QString& chiave)
{
    auto* pagina = new QWidget(m_pila);
    auto* l = new QVBoxLayout(pagina);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    m_postiPagina.insert(chiave, l);
    m_pagine.insert(chiave, pagina);
    m_pila->addWidget(pagina);
    auto* linguetta = new Linguetta({}, {}, false, this);
    linguetta->setObjectName(QStringLiteral("linguetta_%1").arg(chiave));
    connect(linguetta, &QPushButton::clicked, this, [this, chiave] {
        m_toccata = true;
        apriPagina(chiave);
    });
    m_linguette.insert(chiave, linguetta);
    return pagina;
}

void SchermataLinguette::aggiornaPagine(const QList<PaginaCassa>& pagine)
{
    if (pagine == m_disposte)
        return;
    // Quelle dell'utente si rifanno da capo
    for (const auto& vecchia : std::as_const(m_disposte)) {
        if (vecchia.delProgramma())
            continue;
        auto* w = m_pagine.take(vecchia.chiave);
        m_postiPagina.remove(vecchia.chiave);
        m_tasti.removeIf([w](const Tasto& t) { return w->isAncestorOf(t.pulsante); });
        delete w;
        delete m_linguette.take(vecchia.chiave);
    }
    m_disposte = pagine;
    QString prima;   // la prima che si vede, se quella aperta non c'è più
    bool aperta = false;
    for (const auto& p : pagine) {
        if (!p.delProgramma()) {
            aggiungiPagina(p.chiave);
            riempi(p);
        }
        auto* l = m_linguette.value(p.chiave);
        m_sopra->removeWidget(l);
        m_lato->removeWidget(l);
        l->imposta(p.nome, p.colore, p.lato);
        (p.lato ? static_cast<QBoxLayout*>(m_lato) : m_sopra)->addWidget(l);
        l->setVisible(p.visibile);
        if (p.visibile && prima.isEmpty())
            prima = p.chiave;
        aperta |= p.visibile && p.chiave == m_pagina;
    }
    // All'avvio si apre la prima; poi resta aperta quella toccata
    apriPagina(aperta && m_toccata ? m_pagina : prima);
}

void SchermataLinguette::riempi(const PaginaCassa& pagina)
{
    auto* g = new QGridLayout;
    g->setSpacing(6);
    const int colonne = pagina.colonne();
    const int lettere = colonne == 2 ? 22 : colonne == 3 ? 13 : 10;
    for (int i = 0; i < pagina.tasti.size(); ++i) {
        const auto& t = pagina.tasti[i];
        const auto azione = t.tipo == TastoPagina::Tipo::Azione ? azioneCassa(t.valore) : std::nullopt;
        auto* b = tasto(QString(), testoSuRighe(t.testo(), lettere),
                        azione ? azione->icona : t.tipo == TastoPagina::Tipo::Banconota ? QStringLiteral("contanti") : QString(),
                        Tinta::Normale, colonne == 2 ? 14 : 12);
        b->setObjectName(QStringLiteral("%1_%2").arg(pagina.chiave).arg(i));
        b->disconnect(this);
        connect(b, &QPushButton::clicked, this, [this, t] {
            switch (t.tipo) {
            case TastoPagina::Tipo::Azione: emit premuto(t.valore); break;
            case TastoPagina::Tipo::Articolo: emit articolo(t.valore, t.testo()); break;
            case TastoPagina::Tipo::Reparto: emit reparto(t.valore.toInt()); break;
            case TastoPagina::Tipo::Banconota: emit banconota(t.valore.toInt()); break;
            }
        });
        if (!t.colore.isEmpty())
            m_tasti.last().sfondo = coloreTasto(t.colore);
        g->addWidget(b, i / colonne, i % colonne);
    }
    for (int c = 0; c < colonne; ++c)
        g->setColumnStretch(c, 1);
    m_postiPagina[pagina.chiave]->addLayout(g, 1);
}

void SchermataLinguette::apriPagina(const QString& chiave)
{
    if (!m_pagine.contains(chiave))
        return;
    m_pagina = chiave;
    m_pila->setCurrentWidget(m_pagine.value(chiave));
    for (auto it = m_linguette.cbegin(); it != m_linguette.cend(); ++it)
        it.value()->setChecked(it.key() == chiave);
}

QPushButton* SchermataLinguette::tasto(const QString& chiave, const QString& testo, const QString& icona, Tinta tinta, int punti)
{
    auto* b = new QPushButton(staccato(testo), this);
    b->setObjectName(QStringLiteral("l_%1").arg(chiave));   // i comandi veri hanno già il nome senza "l_"
    b->setFocusPolicy(Qt::NoFocus);   // il fuoco resta sul campo del lettore barcode
    b->setMinimumSize(60, 44);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    b->setProperty("icona_fissa", true);
    connect(b, &QPushButton::clicked, this, [this, chiave] { emit premuto(chiave); });
    m_tasti << Tasto{b, icona, tinta, punti};
    return b;
}

void SchermataLinguette::ospita(const Pezzi& p)
{
    m_postoRighe->insertWidget(0, p.righe, 1);
    m_sottoScontrino->addWidget(p.messaggio);
    m_sottoScontrino->addWidget(p.avvisoRt);   // si accende da solo (VistaCassa::segnalaRt)
    m_sottoScontrino->addWidget(p.scontrini);
    m_postoCodice->addWidget(p.codice);
    m_postoTastierino->addWidget(p.tastierino);
    m_scorriReparti->setWidget(p.reparti);
    m_postoGiornale->addWidget(p.giornale);
    for (auto* w : {p.righe, p.messaggio, p.scontrini, p.codice, p.tastierino, p.reparti, p.giornale})
        w->show();
}

void SchermataLinguette::lascia()
{
    if (auto* w = m_scorriReparti->takeWidget())
        w->setParent(parentWidget());
}

void SchermataLinguette::applica(const AspettoCassa& a)
{
    aggiornaPagine(a.pagine);
    m_scala = a.scala();
    const auto& c = coloriAttuali();
    auto carattere = [&a](QWidget* w, int punti, bool grassetto, const QString& famiglia = {}) {
        QFont f = w->font();
        if (!famiglia.isEmpty())
            f.setFamily(famiglia);
        f.setPointSize(a.punti(punti));
        f.setBold(grassetto);
        w->setFont(f);
    };
    // Prima i fogli di stile, poi i caratteri: impostare lo stile rimette quelli dell'applicazione
    m_riquadro->setStyleSheet(QStringLiteral("#riquadro_cassa { background: %1; border: 2px solid %2; border-radius: 8px; }")
                                  .arg(c.superficie.name(), c.bordo.name()));
    m_carta->setStyleSheet(QStringLiteral(
                               "#carta_scontrino { background: %1; border: 2px solid %2; border-radius: 8px; }"
                               "#carta_scontrino QTableWidget, #carta_scontrino QTextEdit {"
                               " background: %1; color: %3; border: none; font-family: '%4'; }"
                               "#carta_scontrino QTableWidget::item { color: %3; border: none; padding: 0 4px; }"
                               "#carta_scontrino QTableWidget::item:selected { background: %5; color: %3; }"
                               "#carta_scontrino QHeaderView { background: %1; }"
                               "#carta_scontrino QHeaderView::section { background: %1; color: %3; border: none;"
                               " border-bottom: 2px dashed %3; padding: 4px 3px; font-family: '%4'; font-weight: normal; }"
                               "#conto_scontrino { background: %1; color: %3; border-top: 2px dashed %3;"
                               " padding: 4px 6px 0 6px; font-family: '%4'; }")
                               .arg(c.superficie.name(), c.bordo.name(), c.testo.name(),
                                    carattereScontrino(), c.primarioTenue.name()));
    m_cornice->setStyleSheet(QStringLiteral("#cornice_pagine { background: %1; border: 2px solid %2; border-radius: 8px; }")
                                 .arg(c.superficie.name(), c.primario.name()));
    for (auto* l : {m_titoloPezzi, m_titoloTotale})
        l->setStyleSheet(QStringLiteral("color: %1;").arg(c.avviso.name()));
    m_importo->setStyleSheet(m_evidenza ? QStringLiteral("color: %1;").arg(c.successo.name()) : QString());

    const QString fisso = carattereScontrino();
    carattere(m_titolo, 15, true, fisso);
    carattere(m_importo, 27, true, fisso);
    carattere(m_titoloPezzi, 10, true, fisso);
    carattere(m_titoloTotale, 10, true, fisso);
    carattere(m_pezzi, 16, true, fisso);
    carattere(m_totale, 16, true, fisso);
    carattere(m_conto, 12, false, fisso);
    carattere(m_emesso, 12, false, fisso);
    for (auto* l : std::as_const(m_linguette))
        carattere(l, 11, false);

    // Tasti: contanti e carta pieni, gli altri col bordo del loro colore (come le casse a cui somiglia)
    for (const auto& t : std::as_const(m_tasti)) {
        QColor bordo = c.primario, sfondo = c.superficieAlta, testo = c.testo;
        switch (t.tinta) {
        case Tinta::Normale: break;
        case Tinta::Verde: sfondo = QColor(0x2e, 0x7d, 0x32); bordo = QColor(0x66, 0xbb, 0x6a); testo = Qt::white; break;
        case Tinta::Blu: sfondo = QColor(0x15, 0x65, 0xc0); bordo = QColor(0x64, 0xb5, 0xf6); testo = Qt::white; break;
        case Tinta::Arancio: bordo = c.avviso; break;
        case Tinta::Rosso: bordo = c.pericolo; testo = c.pericolo; break;
        }
        const bool pieno = t.tinta == Tinta::Verde || t.tinta == Tinta::Blu || t.sfondo.isValid();
        if (t.sfondo.isValid()) {
            sfondo = t.sfondo;
            bordo = t.sfondo.lighter(150);
            testo = Qt::white;
        }
        t.pulsante->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; border: 2px solid %3;"
                                                 " border-radius: 8px; padding: 2px 4px; }"
                                                 "QPushButton:pressed { background: %4; }")
                                      .arg(sfondo.name(), testo.name(), bordo.name(),
                                           pieno ? sfondo.darker(140).name() : c.primarioTenue.name()));
        carattere(t.pulsante, t.punti, true);
        const int lato = a.punti(22);
        // Col testo molto grande lo spazio serve alla scritta
        t.pulsante->setIcon(a.testo == AspettoCassa::Testo::MoltoGrande || t.icona.isEmpty() ? QIcon() : iconaMenu(t.icona, testo, lato * 2));
        t.pulsante->setIconSize(QSize(lato, lato));
    }
    for (auto it = m_banconote.cbegin(); it != m_banconote.cend(); ++it)
        it.value()->setVisible(a.tagliContanti.contains(it.key()));
    const int s = a.tastoShopper();
    m_shopper->setVisible(s >= 0);
    if (s >= 0)
        m_shopper->setText(staccato(QString(a.tastiRapidi[s].etichetta).replace(QLatin1Char(' '), QLatin1Char('\n'))));
}

qint64 SchermataLinguette::pezzi(const Carrello& c)
{
    qint64 n = 0;
    for (const auto& r : c.righe()) {
        const auto m = r.quantita.millesimi();
        n += m % 1000 == 0 ? m / 1000 : 1;
    }
    return n;
}

void SchermataLinguette::mostraRiquadro(const QString& titolo, Money importo, qint64 pezzi, Money totale, bool evidenza)
{
    m_titolo->setText(titolo);
    m_importo->setText(euro(importo));
    m_pezzi->setText(QString::number(pezzi));
    m_totale->setText(totale.toString());
    if (evidenza != m_evidenza) {
        m_evidenza = evidenza;
        const QFont f = m_importo->font();
        m_importo->setStyleSheet(evidenza ? QStringLiteral("color: %1;").arg(coloriAttuali().successo.name()) : QString());
        m_importo->setFont(f);
    }
}

QList<SchermataLinguette::RigaConto> SchermataLinguette::conto(const Carrello& c) const
{
    QList<RigaConto> t{{QStringLiteral("TOTALE COMPLESSIVO"), c.totale().toString(), true}};
    if (!c.credito().isZero())
        t.append({QStringLiteral("MERCE RESA"), QStringLiteral("-") + c.credito().toString()});
    for (const auto& p : c.pagamenti())
        t.append({nomePagamento(p.tipo).toUpper(), p.importo.toString()});
    if (!c.pagamenti().isEmpty() || !c.credito().isZero()) {
        const Money residuo = c.residuo();
        t.append(residuo > Money() ? RigaConto{QStringLiteral("DA PAGARE"), residuo.toString(), true}
                                   : RigaConto{QStringLiteral("RESTO"), (-residuo).toString(), true});
    }
    t.append({QStringLiteral("N. PEZZI"), QString::number(pezzi(c))});
    if (!c.codiceFiscale().isEmpty())
        t.append({QStringLiteral("C.F."), c.codiceFiscale()});
    if (!c.codiceLotteria().isEmpty())
        t.append({QStringLiteral("LOTTERIA"), c.codiceLotteria()});
    return t;
}

void SchermataLinguette::mostraInCorso(const Carrello& c)
{
    m_conto->setVisible(!c.vuoto());
    if (!c.vuoto()) {
        QString t;
        for (const auto& r : conto(c))
            t += rigaConto(r.nome, r.valore.toHtmlEscaped(), r.forte);
        m_conto->setText(QStringLiteral("<table width='100%' cellspacing='0' cellpadding='1'>%1</table>").arg(t));
    }
    m_foglio->setCurrentIndex(0);
}

void SchermataLinguette::mostraEmesso(const Carrello& c, const QStringList& piede)
{
    // Come la stampante: righe di un numero fisso di caratteri, incolonnate con gli spazi
    const int largo = m_foglio->contentsRect().width() - 2 * int(m_emesso->document()->documentMargin())
        - style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    const int colonne = std::clamp(int(largo / QFontMetricsF(m_emesso->font()).horizontalAdvance(QLatin1Char('0'))) - 1, 24, 60);
    constexpr int perIva = 5, perPrezzo = 10;
    const int perNome = colonne - perIva - perPrezzo;
    QStringList righe;
    auto scrivi = [&](const QString& testo, bool forte = false) {
        const QString t = testo.toHtmlEscaped();
        righe << (forte ? QStringLiteral("<b>%1</b>").arg(t) : t);
    };
    auto articolo = [&](QString nome, const QString& iva, const QString& prezzo) {
        // Le descrizioni lunghe continuano sulla riga dopo, spezzate a uno spazio se c'è
        QString resto;
        if (nome.size() > perNome) {
            int taglio = nome.lastIndexOf(QLatin1Char(' '), perNome);
            if (taglio < perNome / 2)
                taglio = perNome;
            resto = nome.mid(taglio).trimmed();
            nome.truncate(taglio);
        }
        scrivi(nome.leftJustified(perNome) + iva.rightJustified(perIva) + prezzo.rightJustified(perPrezzo));
        for (; !resto.isEmpty(); resto = resto.mid(colonne - 2))
            scrivi(QStringLiteral("  ") + resto.left(colonne - 2));
    };
    auto due = [&](const QString& a, const QString& b, bool forte = false) {
        scrivi(a + b.rightJustified(std::max(int(b.size()) + 1, colonne - int(a.size()))), forte);
    };
    const QString trattini(colonne, QLatin1Char('-'));

    articolo(QStringLiteral("DESCRIZIONE"), QStringLiteral("IVA"), QStringLiteral("PREZZO €"));
    scrivi(trattini);
    for (const auto& r : c.righe()) {
        articolo(r.descrizione.simplified().toUpper(), nomeIva(r.iva), (r.totale() + r.sconto).toString());
        if (r.quantita != Quantita::pezzi(1))
            scrivi(QStringLiteral("  %1 x %2").arg(r.quantita.toString(), r.prezzoUnitario.toString()));
        if (!r.sconto.isZero())
            due(QStringLiteral("  SCONTO"), QStringLiteral("-") + r.sconto.toString());
    }
    scrivi(trattini);
    Money imposta;
    for (const auto& r : c.riepilogoIva())
        imposta += r.imposta;
    const auto fine = conto(c);
    for (int i = 0; i < fine.size(); ++i) {
        due(fine[i].nome, fine[i].valore, fine[i].forte);
        if (i == 0)   // subito sotto il totale, come sul documento commerciale
            due(QStringLiteral("DI CUI IVA"), imposta.toString());
    }
    scrivi(trattini);
    for (const auto& riga : piede)
        scrivi(riga);
    m_emesso->setHtml(QStringLiteral("<div style='white-space: pre; font-family: \"%1\";'>%2</div>")
                          .arg(carattereScontrino(), righe.join(QStringLiteral("<br>"))));
    m_foglio->setCurrentIndex(1);
    // Spesa lunga: in vista la fine, con totale e resto (anche dopo che la pagina ha preso le sue misure)
    auto inFondo = [this] { m_emesso->verticalScrollBar()->setValue(m_emesso->verticalScrollBar()->maximum()); };
    inFondo();
    QTimer::singleShot(0, m_emesso, inFondo);
}

} // namespace mdr
