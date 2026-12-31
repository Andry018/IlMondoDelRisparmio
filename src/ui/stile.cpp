#include "stile.h"

#include <algorithm>
#include <QTabWidget>
#include <QTabBar>
#include <QTableWidget>
#include <QScroller>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QAbstractSpinBox>
#include <QTableView>
#include <QHeaderView>
#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QHash>
#include <QPalette>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QWidget>
#include <QStyle>
#include <QStyleOptionTab>

#include <cmath>
#include <numbers>

namespace mdr {

namespace {

// Colori del negozio (provvisori, finché non arriva il logo): verde acqua del "risparmio".
// Cambiando questi tre cambiano cassa e gestione insieme.
const QColor primarioChiaro(0x0f, 0x76, 0x6e);
const QColor primarioScuroChiaro(0x0b, 0x5d, 0x57);
const QColor primarioTenueChiaro(0xd9, 0xf2, 0xee);

TemaStile g_tema = TemaStile::Chiaro;

QString n(const QColor& c)
{
    return c.name();
}

} // namespace

const ColoriStile& coloriStile(TemaStile tema)
{
    static const ColoriStile chiaro{
        primarioChiaro, primarioScuroChiaro, primarioTenueChiaro, Qt::white,
        QColor(0xf3, 0xf5, 0xf7), Qt::white, QColor(0xf7, 0xf9, 0xfa), QColor(0xd9, 0xdf, 0xe5),
        QColor(0x1f, 0x29, 0x33), QColor(0x5f, 0x6b, 0x7a),
        QColor(0x2e, 0x7d, 0x32), QColor(0xc6, 0x28, 0x28), QColor(0xb2, 0x6a, 0x00)};
    static const ColoriStile scuro{
        QColor(0x2d, 0xbd, 0xac), QColor(0x1f, 0x93, 0x86), QColor(0x17, 0x40, 0x3c), QColor(0x0c, 0x1f, 0x1d),
        QColor(0x1d, 0x21, 0x26), QColor(0x26, 0x2b, 0x31), QColor(0x2c, 0x32, 0x39), QColor(0x3b, 0x43, 0x4c),
        QColor(0xe6, 0xe9, 0xec), QColor(0x9b, 0xa6, 0xb1),
        QColor(0x66, 0xbb, 0x6a), QColor(0xf8, 0x71, 0x71), QColor(0xff, 0xb7, 0x4d)};
    // Alto contrasto: nero e bianco pieni, selezione gialla (luce forte sul banco, vista stanca)
    static const ColoriStile contrasto{
        QColor(0xff, 0xd6, 0x00), QColor(0xff, 0xea, 0x70), QColor(0x4a, 0x40, 0x00), Qt::black,
        Qt::black, Qt::black, QColor(0x12, 0x12, 0x12), Qt::white,
        Qt::white, QColor(0xe0, 0xe0, 0xe0),
        QColor(0x7c, 0xff, 0x7c), QColor(0xff, 0x6e, 0x6e), QColor(0xff, 0xd6, 0x00)};
    // Blu notte: fondo blu scuro, bordi chiari e scritte arancioni, come le casse dei supermercati
    static const ColoriStile bluNotte{
        QColor(0x6f, 0xa8, 0xff), QColor(0x4b, 0x86, 0xe0), QColor(0x2a, 0x3a, 0x78), QColor(0x08, 0x10, 0x2b),
        QColor(0x0d, 0x11, 0x2b), QColor(0x15, 0x1a, 0x3a), QColor(0x1f, 0x26, 0x50), QColor(0x46, 0x52, 0x8f),
        QColor(0xf0, 0xf3, 0xff), QColor(0xab, 0xb5, 0xda),
        QColor(0x5f, 0xd3, 0x8a), QColor(0xff, 0x7b, 0x7b), QColor(0xff, 0xb3, 0x47)};
    static const ColoriStile azzurro{
        QColor(0x1d, 0x5f, 0xa8), QColor(0x17, 0x4c, 0x87), QColor(0xd8, 0xe7, 0xf8), Qt::white,
        QColor(0xe9, 0xf0, 0xf8), Qt::white, QColor(0xf3, 0xf7, 0xfc), QColor(0xc5, 0xd4, 0xe4),
        QColor(0x1b, 0x28, 0x36), QColor(0x55, 0x66, 0x7a),
        QColor(0x2b, 0x7a, 0x2f), QColor(0xc2, 0x2f, 0x2f), QColor(0xa8, 0x5c, 0x00)};
    switch (tema) {
    case TemaStile::Scuro: return scuro;
    case TemaStile::Contrasto: return contrasto;
    case TemaStile::BluNotte: return bluNotte;
    case TemaStile::Azzurro: return azzurro;
    case TemaStile::Chiaro: break;
    }
    return chiaro;
}

QList<TemaStile> tuttiITemi()
{
    return {TemaStile::Chiaro, TemaStile::Azzurro, TemaStile::BluNotte, TemaStile::Scuro, TemaStile::Contrasto};
}

QString nomeTema(TemaStile tema)
{
    switch (tema) {
    case TemaStile::Scuro: return QStringLiteral("Scuro");
    case TemaStile::Contrasto: return QStringLiteral("Alto contrasto");
    case TemaStile::BluNotte: return QStringLiteral("Blu notte");
    case TemaStile::Azzurro: return QStringLiteral("Azzurro");
    case TemaStile::Chiaro: break;
    }
    return QStringLiteral("Chiaro");
}

QString chiaveTema(TemaStile tema)
{
    switch (tema) {
    case TemaStile::Scuro: return QStringLiteral("scuro");
    case TemaStile::Contrasto: return QStringLiteral("contrasto");
    case TemaStile::BluNotte: return QStringLiteral("blu_notte");
    case TemaStile::Azzurro: return QStringLiteral("azzurro");
    case TemaStile::Chiaro: break;
    }
    return QStringLiteral("chiaro");
}

TemaStile temaDaChiave(const QString& chiave, TemaStile altrimenti)
{
    for (const auto t : tuttiITemi())
        if (chiaveTema(t) == chiave)
            return t;
    return altrimenti;
}

QIcon campioneTema(TemaStile tema)
{
    const auto& c = coloriStile(tema);
    QPixmap px(56, 36);
    px.fill(c.sfondo);
    QPainter p(&px);
    p.fillRect(QRect(6, 6, 24, 24), c.superficieAlta);
    p.fillRect(QRect(34, 6, 16, 10), c.primario);
    p.fillRect(QRect(34, 20, 16, 10), c.testo);
    p.setPen(QPen(QColor(0x80, 0x80, 0x80), 2));
    p.drawRect(QRect(1, 1, 54, 34));
    return QIcon(px);
}

TemaStile caricaTema(const QString& file)
{
    return temaDaChiave(QSettings(file, QSettings::IniFormat).value(QStringLiteral("aspetto/tema")).toString());
}

void salvaTema(const QString& file, TemaStile tema)
{
    QSettings(file, QSettings::IniFormat).setValue(QStringLiteral("aspetto/tema"), chiaveTema(tema));
}

TemaStile temaAttuale()
{
    return g_tema;
}

const ColoriStile& coloriAttuali()
{
    return coloriStile(g_tema);
}

QString foglioDiStile(const ColoriStile& c)
{
    // Solo quello che Fusion non fa già bene con la palette: tasti, campi, tabelle, riquadri,
    // linguette, barre di scorrimento. Combo e spin restano a Fusion (con il bordo in QSS perderebbero
    // le frecce). I tasti colorati della cassa hanno il loro stile, che vince su questo.
    return QStringLiteral(R"(
QMainWindow, QDialog { background: %1; }
QDialogButtonBox { dialogbuttonbox-buttons-have-icons: 0; }
QPushButton {
    background: %2; color: %3; border: 1px solid %4; border-radius: 6px; padding: 5px 8px;
}
QPushButton:hover { border-color: %5; }
QPushButton:pressed, QPushButton:checked { background: %6; border-color: %5; }
QPushButton:disabled { color: %7; background: %8; border-color: %4; }
QPushButton:default { background: %5; color: %9; border-color: %10; font-weight: 600; }
QPushButton:default:pressed { background: %10; }
QPushButton:default:disabled { color: %7; background: %8; border-color: %4; }
QLineEdit, QPlainTextEdit, QTextEdit {
    background: %2; color: %3; border: 1px solid %4; border-radius: 5px; padding: 4px 6px;
    selection-background-color: %5; selection-color: %9;
}
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus { border: 1px solid %5; }
QLineEdit:disabled { color: %7; background: %8; }
QTableView, QTableWidget, QListView, QListWidget, QTreeView {
    background: %2; color: %3; border: 1px solid %4; border-radius: 6px; gridline-color: %8;
    selection-background-color: %6; selection-color: %3; alternate-background-color: %8;
}
QHeaderView::section {
    background: %8; color: %7; border: none; border-bottom: 1px solid %4; border-right: 1px solid %4;
    padding: 5px 6px; font-weight: 600;
}
QGroupBox {
    background: %2; border: 1px solid %4; border-radius: 8px; margin-top: 16px; padding-top: 6px;
}
QGroupBox::title {
    subcontrol-origin: margin; subcontrol-position: top left; left: 10px; padding: 0 4px;
    color: %7; font-weight: 600;
}
QTabWidget::pane { border: none; background: %1; }
QTabBar::tab {
    background: transparent; color: %7; padding: 7px 14px; border: none; border-bottom: 2px solid transparent;
}
QTabBar::tab:selected { color: %5; border-bottom: 2px solid %5; font-weight: 600; }
QTabBar::tab:hover:!selected { color: %3; }
QTabBar::tab:disabled { color: %4; }
QStatusBar { background: %8; border-top: 1px solid %4; color: %7; }
QToolTip { background: %3; color: %2; border: none; padding: 4px 6px; }
QScrollBar:vertical { background: transparent; width: 12px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 12px; margin: 2px; }
QScrollBar::handle:vertical { background: %4; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:horizontal { background: %4; border-radius: 4px; min-width: 30px; }
QScrollBar::handle:hover { background: %7; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QCheckBox, QRadioButton, QLabel { color: %3; }
QLabel[ruolo="nota"] { color: %7; }
)")
        .arg(n(c.sfondo), n(c.superficie), n(c.testo), n(c.bordo), n(c.primario), n(c.primarioTenue),
             n(c.testoSecondario), n(c.superficieAlta), n(c.testoSuPrimario))
        .arg(n(c.primarioScuro));
}

namespace {

void iconaDalTesto(QPushButton* b);   // più sotto, con le icone

// Fogli di stile delle singole viste: i colori scritti dal tema di prima diventano quelli del nuovo, e
// palette(...), che si legge una volta sola, si rilegge.
void aggiornaStiliDeiWidget(const ColoriStile& da, const ColoriStile& a)
{
    static const QRegularExpression colore(QStringLiteral("(background: )?(#[0-9a-f]{6})"));
    const QList<std::pair<QString, QString>> coppie{
        {n(da.pericolo), n(a.pericolo)}, {n(da.successo), n(a.successo)}, {n(da.avviso), n(a.avviso)},
        {n(da.testoSecondario), n(a.testoSecondario)}, {n(da.primario), n(a.primario)},
        {n(da.primarioTenue), n(a.primarioTenue)}};
    const auto widget = QApplication::allWidgets();
    for (QWidget* w : widget) {
        const QString prima = w->styleSheet();
        if (prima.isEmpty())
            continue;
        QString dopo;
        qsizetype fine = 0;
        for (auto it = colore.globalMatch(prima); it.hasNext();) {
            const auto m = it.next();
            QString nuovo = m.captured(2);
            // Sfondi: solo quelli del colore del negozio (sul verde e sul rosso pieni la scritta resta bianca)
            const bool sfondo = !m.captured(1).isEmpty();
            for (const auto& [x, y] : coppie)
                if (x == nuovo) {
                    if (!sfondo || x == n(da.primario) || x == n(da.primarioTenue))
                        nuovo = y;
                    break;
                }
            dopo += QStringView(prima).mid(fine, m.capturedStart(2) - fine);
            dopo += nuovo;
            fine = m.capturedEnd();
        }
        dopo += QStringView(prima).mid(fine);
        if (dopo == prima && !prima.contains(QLatin1String("palette(")))
            continue;
        const QFont f = w->font();
        w->setStyleSheet(QString());
        w->setStyleSheet(dopo);
        w->setFont(f);
    }
}

} // namespace

void applicaStile(TemaStile tema)
{
    const TemaStile prima = g_tema;
    g_tema = tema;
    const auto& c = coloriStile(tema);
    QPalette p = QApplication::style()->standardPalette();
    p.setColor(QPalette::Window, c.sfondo);
    p.setColor(QPalette::WindowText, c.testo);
    p.setColor(QPalette::Base, c.superficie);
    p.setColor(QPalette::AlternateBase, c.superficieAlta);
    p.setColor(QPalette::Text, c.testo);
    p.setColor(QPalette::Button, c.superficie);
    p.setColor(QPalette::ButtonText, c.testo);
    p.setColor(QPalette::ToolTipBase, c.testo);
    p.setColor(QPalette::ToolTipText, c.superficie);
    p.setColor(QPalette::PlaceholderText, c.testoSecondario);
    p.setColor(QPalette::Highlight, c.primario);
    p.setColor(QPalette::HighlightedText, c.testoSuPrimario);
    p.setColor(QPalette::Link, c.primario);
    p.setColor(QPalette::Mid, c.bordo);
    p.setColor(QPalette::Light, c.superficie);
    p.setColor(QPalette::Dark, c.bordo);
    for (auto ruolo : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText})
        p.setColor(QPalette::Disabled, ruolo, c.testoSecondario);
    QApplication::setPalette(p);
    QString foglio = foglioDiStile(c);
    // Sui fondi scuri le caselle da spuntare di Fusion non si vedono: contorno chiaro, piene se spuntate
    if (c.sfondo.lightness() < 128)
        foglio += QStringLiteral("QCheckBox::indicator, QAbstractItemView::indicator, QGroupBox::indicator {"
                                 " width: 14px; height: 14px; border: 2px solid %1; border-radius: 3px; background: %2; }"
                                 "QCheckBox::indicator:checked, QAbstractItemView::indicator:checked, QGroupBox::indicator:checked {"
                                 " background: %3; border-color: %4; }"
                                 "QCheckBox::indicator:disabled { border-color: %5; }")
                      .arg(n(c.testoSecondario), n(c.superficie), n(c.primario), n(c.testo), n(c.bordo));
    qApp->setStyleSheet(foglio);
    if (tema == prima)
        return;
    aggiornaStiliDeiWidget(coloriStile(prima), c);
    // Icone dei tasti già sullo schermo (gli altri le prendono quando compaiono)
    if (qApp->property("mdr_icone_tasti").toBool())
        for (QWidget* w : QApplication::allWidgets())
            if (auto* b = qobject_cast<QPushButton*>(w); b && b->isVisible())
                iconaDalTesto(b);
}

// ---------------------------------------------------------------------------
// Icone
// ---------------------------------------------------------------------------

QIcon iconaMenu(const QString& nome, const QColor& colore, int lato)
{
    QPixmap px(lato, lato);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(lato / 64.0, lato / 64.0);   // si disegna su una griglia di 64
    QPen penna(colore, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(penna);
    p.setBrush(Qt::NoBrush);
    auto pieno = [&](const QRectF& r) {
        p.setBrush(colore);
        p.drawEllipse(r);
        p.setBrush(Qt::NoBrush);
    };

    if (nome == QLatin1String("cruscotto")) {
        p.drawLine(10, 54, 54, 54);
        p.drawLine(18, 46, 18, 34);
        p.drawLine(30, 46, 30, 20);
        p.drawLine(42, 46, 42, 28);
        p.drawLine(52, 46, 52, 12);
    } else if (nome == QLatin1String("articoli")) {
        QPainterPath t;
        t.moveTo(10, 32); t.lineTo(30, 10); t.lineTo(54, 10); t.lineTo(54, 34); t.lineTo(32, 56); t.closeSubpath();
        p.drawPath(t);
        pieno(QRectF(40, 18, 7, 7));
    } else if (nome == QLatin1String("magazzino")) {
        p.drawRoundedRect(QRectF(10, 22, 44, 32), 3, 3);
        p.drawLine(6, 22, 58, 22);
        p.drawLine(14, 12, 50, 12);
        p.drawLine(14, 12, 6, 22);
        p.drawLine(50, 12, 58, 22);
        p.drawLine(26, 34, 38, 34);
    } else if (nome == QLatin1String("ordini")) {
        p.drawRoundedRect(QRectF(14, 12, 36, 44), 4, 4);
        p.drawRoundedRect(QRectF(24, 7, 16, 9), 2, 2);
        p.drawLine(22, 28, 42, 28);
        p.drawLine(22, 37, 42, 37);
        p.drawLine(22, 46, 34, 46);
    } else if (nome == QLatin1String("etichette")) {
        p.drawRoundedRect(QRectF(8, 14, 48, 36), 4, 4);
        p.setPen(QPen(colore, 3, Qt::SolidLine, Qt::FlatCap));
        for (const int x : {16, 22, 25, 31, 36, 39, 45, 48})
            p.drawLine(x, 22, x, 42);
    } else if (nome == QLatin1String("promozioni")) {
        p.drawLine(16, 50, 48, 14);
        p.drawEllipse(QRectF(12, 12, 13, 13));
        p.drawEllipse(QRectF(39, 39, 13, 13));
    } else if (nome == QLatin1String("vendite")) {
        QPainterPath s;
        s.moveTo(14, 8); s.lineTo(50, 8); s.lineTo(50, 56);
        s.lineTo(44, 51); s.lineTo(38, 56); s.lineTo(32, 51); s.lineTo(26, 56); s.lineTo(20, 51); s.lineTo(14, 56);
        s.closeSubpath();
        p.drawPath(s);
        p.drawLine(22, 22, 42, 22);
        p.drawLine(22, 32, 42, 32);
        p.drawLine(22, 42, 34, 42);
    } else if (nome == QLatin1String("fatture")) {
        QPainterPath d;
        d.moveTo(14, 8); d.lineTo(38, 8); d.lineTo(50, 20); d.lineTo(50, 56); d.lineTo(14, 56); d.closeSubpath();
        p.drawPath(d);
        p.drawLine(38, 8, 38, 20);
        p.drawLine(38, 20, 50, 20);
        p.drawLine(22, 34, 42, 34);
        p.drawLine(22, 44, 42, 44);
    } else if (nome == QLatin1String("clienti")) {
        p.drawEllipse(QRectF(22, 8, 20, 20));
        p.drawArc(QRectF(10, 34, 44, 36), 0, 180 * 16);
    } else if (nome == QLatin1String("fornitori")) {
        p.drawRoundedRect(QRectF(6, 16, 32, 28), 2, 2);
        QPainterPath cab;
        cab.moveTo(38, 24); cab.lineTo(50, 24); cab.lineTo(58, 34); cab.lineTo(58, 44); cab.lineTo(38, 44);
        p.drawPath(cab);
        p.drawEllipse(QRectF(12, 42, 11, 11));
        p.drawEllipse(QRectF(42, 42, 11, 11));
    } else if (nome == QLatin1String("chiusure")) {
        p.drawRoundedRect(QRectF(10, 10, 44, 44), 8, 8);
        QPainterPath z;
        z.moveTo(22, 22); z.lineTo(42, 22); z.lineTo(22, 42); z.lineTo(42, 42);
        p.drawPath(z);
    } else if (nome == QLatin1String("resi")) {
        QPainterPath a;
        a.moveTo(50, 46);
        a.cubicTo(50, 26, 40, 22, 18, 22);
        p.drawPath(a);
        p.drawLine(18, 22, 28, 12);
        p.drawLine(18, 22, 28, 32);
    } else if (nome == QLatin1String("operatori")) {
        p.drawEllipse(QRectF(10, 12, 16, 16));
        p.drawArc(QRectF(2, 34, 32, 30), 0, 180 * 16);
        p.drawEllipse(QRectF(38, 12, 16, 16));
        p.drawArc(QRectF(30, 34, 32, 30), 0, 180 * 16);
    } else if (nome == QLatin1String("negozio")) {
        p.drawRect(QRectF(12, 28, 40, 26));
        QPainterPath tenda;
        tenda.moveTo(8, 28); tenda.lineTo(14, 12); tenda.lineTo(50, 12); tenda.lineTo(56, 28);
        p.drawPath(tenda);
        p.drawLine(8, 28, 56, 28);
        p.drawRect(QRectF(26, 38, 12, 16));
    } else if (nome == QLatin1String("palmare")) {
        p.drawRoundedRect(QRectF(18, 6, 28, 52), 5, 5);
        p.drawLine(28, 49, 36, 49);
        p.drawLine(24, 16, 40, 16);
    } else if (nome == QLatin1String("impostazioni")) {
        for (int i = 0; i < 8; ++i) {
            const double a = i * std::numbers::pi / 4;
            p.drawLine(QPointF(32 + 16 * std::cos(a), 32 + 16 * std::sin(a)), QPointF(32 + 24 * std::cos(a), 32 + 24 * std::sin(a)));
        }
        p.drawEllipse(QRectF(16, 16, 32, 32));
        p.drawEllipse(QRectF(26, 26, 12, 12));
    } else if (nome == QLatin1String("cassa")) {
        p.drawRoundedRect(QRectF(8, 30, 48, 24), 3, 3);
        p.drawRoundedRect(QRectF(16, 10, 32, 14), 3, 3);
        p.drawLine(32, 24, 32, 30);
        p.drawLine(18, 42, 46, 42);
    } else if (nome == QLatin1String("aspetto")) {
        p.drawEllipse(QRectF(8, 8, 48, 48));
        pieno(QRectF(18, 20, 8, 8));
        pieno(QRectF(30, 14, 8, 8));
        pieno(QRectF(41, 22, 8, 8));
        pieno(QRectF(22, 34, 10, 10));
    // --- Tasti della cassa ---
    } else if (nome == QLatin1String("contanti")) {
        // Banconota: rettangolo, cerchio al centro, due angoli
        p.drawRoundedRect(QRectF(4, 16, 56, 32), 4, 4);
        p.drawEllipse(QRectF(24, 24, 16, 16));
        p.drawLine(11, 24, 11, 24);
        p.drawLine(53, 40, 53, 40);
    } else if (nome == QLatin1String("shopper")) {
        // Busta coi manici
        QPainterPath busta;
        busta.moveTo(12, 22); busta.lineTo(52, 22); busta.lineTo(56, 57); busta.lineTo(8, 57); busta.closeSubpath();
        p.drawPath(busta);
        p.drawArc(QRectF(21, 6, 22, 32), 0, 180 * 16);
    } else if (nome == QLatin1String("carta")) {
        // Carta di credito: banda magnetica e numero
        p.drawRoundedRect(QRectF(4, 14, 56, 36), 5, 5);
        p.setPen(QPen(colore, 7, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(5, 25, 59, 25);
        p.setPen(penna);
        p.drawLine(12, 40, 28, 40);
    } else if (nome == QLatin1String("bancomat")) {
        // Carta col chip
        p.drawRoundedRect(QRectF(4, 14, 56, 36), 5, 5);
        p.drawRoundedRect(QRectF(12, 23, 14, 11), 2, 2);
        p.drawLine(12, 42, 26, 42);
        p.drawLine(34, 42, 50, 42);
    } else if (nome == QLatin1String("pagamenti")) {
        // Portafoglio
        p.drawRoundedRect(QRectF(6, 16, 52, 38), 5, 5);
        p.drawLine(12, 16, 44, 8);
        p.drawRoundedRect(QRectF(38, 28, 20, 14), 3, 3);
        pieno(QRectF(44, 32, 6, 6));
    } else if (nome == QLatin1String("articolo_libero")) {
        // Cartellino del prezzo con il più
        QPainterPath t;
        t.moveTo(6, 32); t.lineTo(26, 10); t.lineTo(50, 10); t.lineTo(50, 34); t.lineTo(28, 56); t.closeSubpath();
        p.drawPath(t);
        p.drawLine(28, 33, 40, 33);
        p.drawLine(34, 27, 34, 39);
    } else if (nome == QLatin1String("sconto")) {
        p.drawLine(16, 50, 48, 14);
        p.drawEllipse(QRectF(12, 12, 13, 13));
        p.drawEllipse(QRectF(39, 39, 13, 13));
    } else if (nome == QLatin1String("annulla")) {
        // Cerchio barrato
        p.drawEllipse(QRectF(8, 8, 48, 48));
        p.drawLine(22, 22, 42, 42);
        p.drawLine(42, 22, 22, 42);
    } else if (nome == QLatin1String("storna")) {
        // Riga tolta: righe dello scontrino, l'ultima col meno
        p.drawLine(8, 14, 42, 14);
        p.drawLine(8, 28, 42, 28);
        p.drawEllipse(QRectF(32, 34, 24, 24));
        p.drawLine(38, 46, 50, 46);
    } else if (nome == QLatin1String("quantita")) {
        // Pila di scatole
        p.drawRect(QRectF(8, 34, 22, 20));
        p.drawRect(QRectF(34, 34, 22, 20));
        p.drawRect(QRectF(21, 10, 22, 20));
    } else if (nome == QLatin1String("cassetto")) {
        // Cassetto aperto con la maniglia
        p.drawRect(QRectF(6, 12, 52, 22));
        p.drawRect(QRectF(10, 34, 44, 20));
        p.drawLine(26, 44, 38, 44);
    } else if (nome == QLatin1String("ristampa")) {
        // Stampante con il foglio
        p.drawRoundedRect(QRectF(6, 24, 52, 22), 4, 4);
        p.drawRect(QRectF(18, 8, 28, 16));
        p.drawRect(QRectF(18, 38, 28, 18));
        pieno(QRectF(47, 30, 5, 5));
    } else if (nome == QLatin1String("cerca")) {
        p.drawEllipse(QRectF(8, 8, 32, 32));
        p.setPen(QPen(colore, 7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(37, 37, 54, 54);
    } else if (nome == QLatin1String("codice_fiscale")) {
        // Tessera con la persona
        p.drawRoundedRect(QRectF(4, 12, 56, 40), 5, 5);
        p.drawEllipse(QRectF(12, 20, 14, 14));
        p.drawArc(QRectF(9, 36, 20, 16), 0, 180 * 16);
        p.drawLine(34, 26, 52, 26);
        p.drawLine(34, 38, 48, 38);
    } else if (nome == QLatin1String("verifica_prezzo")) {
        // Cartellino con il punto interrogativo
        QPainterPath t;
        t.moveTo(6, 32); t.lineTo(26, 10); t.lineTo(50, 10); t.lineTo(50, 34); t.lineTo(28, 56); t.closeSubpath();
        p.drawPath(t);
        QPainterPath d;
        d.moveTo(23, 27); d.cubicTo(23, 19, 37, 19, 37, 27); d.cubicTo(37, 32, 30, 32, 30, 38);
        p.drawPath(d);
        pieno(QRectF(28, 43, 5, 5));
    } else if (nome == QLatin1String("operatore")) {
        p.drawEllipse(QRectF(22, 8, 20, 20));
        p.drawArc(QRectF(10, 34, 44, 36), 0, 180 * 16);
    // --- Tasti della gestione (iconaPerTesto) ---
    } else if (nome == QLatin1String("piu")) {
        p.setPen(QPen(colore, 7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(32, 12, 32, 52);
        p.drawLine(12, 32, 52, 32);
    } else if (nome == QLatin1String("modifica")) {
        // Matita
        QPainterPath m;
        m.moveTo(12, 52); m.lineTo(16, 38); m.lineTo(42, 12); m.lineTo(52, 22); m.lineTo(26, 48); m.closeSubpath();
        p.drawPath(m);
        p.drawLine(36, 18, 46, 28);
    } else if (nome == QLatin1String("salva")) {
        // Dischetto
        QPainterPath d;
        d.moveTo(10, 10); d.lineTo(46, 10); d.lineTo(54, 18); d.lineTo(54, 54); d.lineTo(10, 54); d.closeSubpath();
        p.drawPath(d);
        p.drawRect(QRectF(20, 10, 20, 14));
        p.drawRect(QRectF(18, 36, 28, 18));
    } else if (nome == QLatin1String("aggiorna")) {
        // Due frecce in cerchio
        p.drawArc(QRectF(12, 12, 40, 40), 30 * 16, 150 * 16);
        p.drawArc(QRectF(12, 12, 40, 40), 210 * 16, 150 * 16);
        p.drawLine(QPointF(49.3, 22), QPointF(50, 11));
        p.drawLine(QPointF(49.3, 22), QPointF(39, 20));
        p.drawLine(QPointF(14.7, 42), QPointF(14, 53));
        p.drawLine(QPointF(14.7, 42), QPointF(25, 44));
    } else if (nome == QLatin1String("importa") || nome == QLatin1String("esporta")) {
        // Vassoio con la freccia che entra (importa) o esce (esporta)
        p.drawLine(10, 40, 10, 54);
        p.drawLine(10, 54, 54, 54);
        p.drawLine(54, 54, 54, 40);
        p.drawLine(32, 8, 32, 40);
        if (nome == QLatin1String("importa")) {
            p.drawLine(32, 40, 22, 30);
            p.drawLine(32, 40, 42, 30);
        } else {
            p.drawLine(32, 8, 22, 18);
            p.drawLine(32, 8, 42, 18);
        }
    } else if (nome == QLatin1String("attenzione")) {
        // Triangolo col punto esclamativo
        QPainterPath t;
        t.moveTo(32, 9); t.lineTo(57, 53); t.lineTo(7, 53); t.closeSubpath();
        p.drawPath(t);
        p.drawLine(32, 26, 32, 38);
        pieno(QRectF(30, 44, 4, 4));
    } else if (nome == QLatin1String("spunta")) {
        p.drawEllipse(QRectF(8, 8, 48, 48));
        p.drawLine(20, 33, 28, 41);
        p.drawLine(28, 41, 44, 24);
    } else if (nome == QLatin1String("elenco")) {
        for (const int y : {16, 32, 48}) {
            pieno(QRectF(9, y - 3, 6, 6));
            p.drawLine(22, y, 54, y);
        }
    } else if (nome == QLatin1String("storico")) {
        // Orologio
        p.drawEllipse(QRectF(8, 8, 48, 48));
        p.drawLine(32, 18, 32, 32);
        p.drawLine(32, 32, 42, 38);
    } else if (nome == QLatin1String("chiave")) {
        p.drawEllipse(QRectF(6, 20, 22, 22));
        p.drawLine(28, 31, 56, 31);
        p.drawLine(48, 31, 48, 41);
        p.drawLine(56, 31, 56, 39);
    } else if (nome == QLatin1String("collegamento")) {
        // Spina
        p.drawRoundedRect(QRectF(18, 22, 28, 20), 4, 4);
        p.drawLine(26, 10, 26, 22);
        p.drawLine(38, 10, 38, 22);
        p.drawLine(32, 42, 32, 56);
    } else if (nome == QLatin1String("esci")) {
        // Porta con la freccia
        QPainterPath porta;
        porta.moveTo(30, 10); porta.lineTo(10, 10); porta.lineTo(10, 54); porta.lineTo(30, 54);
        p.drawPath(porta);
        p.drawLine(24, 32, 54, 32);
        p.drawLine(54, 32, 44, 22);
        p.drawLine(54, 32, 44, 42);
    } else {
        pieno(QRectF(24, 24, 16, 16));
    }
    return QIcon(px);
}

QString iconaPerTesto(const QString& testo)
{
    // Inizio del testo del tasto -> disegno. Prima le frasi più lunghe ("chiudi e registra" prima
    // di "chiudi"). Tasti che non sono qui restano senza icona: meglio niente che un'icona a caso.
    static const QList<QPair<QString, QString>> regole{
        {QStringLiteral("chiudi e registra"), QStringLiteral("spunta")},
        {QStringLiteral("controlla ora"), QStringLiteral("aggiorna")},
        {QStringLiteral("nota di credito"), QStringLiteral("resi")},
        {QStringLiteral("per il commercialista"), QStringLiteral("fatture")},
        {QStringLiteral("cambia password"), QStringLiteral("chiave")},
        {QStringLiteral("giacenze da file"), QStringLiteral("importa")},
        {QStringLiteral("scegli file"), QStringLiteral("importa")},
        {QStringLiteral("pagina di prova"), QStringLiteral("ristampa")},
        {QStringLiteral("annulla inventario"), QStringLiteral("annulla")},
        {QStringLiteral("nuov"), QStringLiteral("piu")},
        {QStringLiteral("aggiungi"), QStringLiteral("piu")},
        {QStringLiteral("crea"), QStringLiteral("piu")},
        {QStringLiteral("modifica"), QStringLiteral("modifica")},
        {QStringLiteral("anagrafica"), QStringLiteral("modifica")},
        {QStringLiteral("rettifica"), QStringLiteral("modifica")},
        {QStringLiteral("salva"), QStringLiteral("salva")},
        {QStringLiteral("aggiorna"), QStringLiteral("aggiorna")},
        {QStringLiteral("ricontrolla"), QStringLiteral("aggiorna")},
        {QStringLiteral("calcola"), QStringLiteral("aggiorna")},
        {QStringLiteral("sincronizza"), QStringLiteral("aggiorna")},
        {QStringLiteral("rigenera"), QStringLiteral("aggiorna")},
        {QStringLiteral("rimetti in coda"), QStringLiteral("aggiorna")},
        {QStringLiteral("installa"), QStringLiteral("aggiorna")},
        {QStringLiteral("controll"), QStringLiteral("spunta")},
        {QStringLiteral("applica"), QStringLiteral("spunta")},
        {QStringLiteral("registra"), QStringLiteral("spunta")},
        {QStringLiteral("segna"), QStringLiteral("spunta")},
        {QStringLiteral("spunta"), QStringLiteral("spunta")},
        {QStringLiteral("importa"), QStringLiteral("importa")},
        {QStringLiteral("scarica"), QStringLiteral("importa")},
        {QStringLiteral("esporta"), QStringLiteral("esporta")},
        {QStringLiteral("stampa"), QStringLiteral("ristampa")},
        {QStringLiteral("anteprima"), QStringLiteral("ristampa")},
        {QStringLiteral("etichett"), QStringLiteral("etichette")},
        {QStringLiteral("carico"), QStringLiteral("magazzino")},
        {QStringLiteral("inventari"), QStringLiteral("ordini")},
        {QStringLiteral("proposta"), QStringLiteral("ordini")},
        {QStringLiteral("prezzi"), QStringLiteral("articoli")},
        {QStringLiteral("storico"), QStringLiteral("storico")},
        {QStringLiteral("movimenti"), QStringLiteral("elenco")},
        {QStringLiteral("vedi"), QStringLiteral("cerca")},
        {QStringLiteral("cerca"), QStringLiteral("cerca")},
        {QStringLiteral("bollo"), QStringLiteral("fatture")},
        {QStringLiteral("accedi"), QStringLiteral("chiave")},
        {QStringLiteral("prova"), QStringLiteral("collegamento")},
        {QStringLiteral("disattiva"), QStringLiteral("annulla")},
        {QStringLiteral("rifiuta"), QStringLiteral("annulla")},
        {QStringLiteral("togli"), QStringLiteral("annulla")},
        {QStringLiteral("esci"), QStringLiteral("esci")},
        {QStringLiteral("chiudi"), QStringLiteral("esci")},
    };
    QString t = testo.section(QLatin1Char('\n'), 0, 0);
    t.remove(QLatin1Char('&'));
    t = t.trimmed().toLower();
    if (t.startsWith(QLatin1Char('+')))
        return QStringLiteral("piu");
    for (const auto& [inizio, icona] : regole)
        if (t.startsWith(inizio))
            return icona;
    return {};
}

namespace {

void iconaDalTesto(QPushButton* b)
{
    static QHash<QString, QIcon> cache;   // stessa icona per tanti tasti: si disegna una volta
    if (b->property("icona_fissa").toBool())
        return;
    const QString nome = iconaPerTesto(b->text().isEmpty() ? b->accessibleName() : b->text());
    if (nome.isEmpty())
        return;
    const QColor colore = b->palette().color(QPalette::ButtonText);
    const QString chiave = nome + colore.name();
    auto it = cache.find(chiave);
    if (it == cache.end())
        it = cache.insert(chiave, iconaMenu(nome, colore, 32));
    b->setIcon(*it);
    if (b->iconSize().width() < 16)
        b->setIconSize(QSize(16, 16));
}

// Filtro dell'applicazione: quando un tasto compare, gli mette l'icona che il suo testo chiede
// (o, se è solo un'icona, il suo nome accessibile: "Aggiorna"). Così valgono anche per le finestre
// di dialogo e per i tasti aggiunti in futuro, senza ricordarsene in ogni vista.
class IconeTasti : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* oggetto, QEvent* evento) override
    {
        if (evento->type() != QEvent::Show)
            return false;
        if (auto* b = qobject_cast<QPushButton*>(oggetto))
            iconaDalTesto(b);
        return false;
    }
};

} // namespace

void installaIconeTasti()
{
    if (qApp->property("mdr_icone_tasti").toBool())
        return;
    qApp->setProperty("mdr_icone_tasti", true);
    qApp->installEventFilter(new IconeTasti(qApp));
}

namespace {

class TabelleComode : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() != QEvent::Polish)
            return false;
        auto* t = qobject_cast<QTableView*>(o);
        if (!t || t->property("compatta").toBool()
            || t->property("comoda").toBool())
            return false;
        t->setProperty("comoda", true);
        auto* righe = t->verticalHeader();
        if (righe->defaultSectionSize() >= 24)   // l'anteprima dell'importazione le vuole basse
            righe->setDefaultSectionSize(std::max(righe->defaultSectionSize(), 40));
        t->horizontalHeader()->setMinimumHeight(38);
        return false;
    }
};

constexpr int kAltezzaTitolo = 25;   // titolo di un gruppo del menu

} // namespace

void ingrandisciPagina(QWidget* pagina)
{
    // Col foglio di stile e non con setFont: al cambio di stile (applicaStile) il carattere tornerebbe piccolo
    pagina->setStyleSheet(QStringLiteral(
        "QLabel, QLineEdit, QComboBox, QAbstractSpinBox, QAbstractItemView, QPlainTextEdit, QGroupBox, QCheckBox { font-size: 13pt; }"
        "QHeaderView::section { font-size: 11pt; }"
        "QCheckBox { padding: 6px 0; } QCheckBox::indicator { width: 26px; height: 26px; }"));
    for (auto* w : pagina->findChildren<QWidget*>()) {
        if (qobject_cast<QLineEdit*>(w) || qobject_cast<QComboBox*>(w) || qobject_cast<QAbstractSpinBox*>(w)) {
            w->setMinimumHeight(42);
        } else if (qobject_cast<QPushButton*>(w)) {
            w->setMinimumHeight(std::max(54, w->minimumHeight()));
            if (!w->property("icona_fissa").toBool())
                w->setStyleSheet(QStringLiteral("QPushButton { font-size: 13pt; }"));
        } else if (auto* tabella = qobject_cast<QTableWidget*>(w)) {
            tabella->verticalHeader()->setDefaultSectionSize(46);
            tabella->setFocusPolicy(Qt::NoFocus);
            tabella->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            QScroller::grabGesture(tabella->viewport(), QScroller::TouchGesture);
        }
    }
}

void ingrandisciLinguette(QTabWidget* pagine)
{
    pagine->setFocusPolicy(Qt::NoFocus);
    pagine->tabBar()->setStyleSheet(QStringLiteral("QTabBar { font-size: 14pt; } QTabBar::tab { padding: 11px 18px; }"));
}

void installaTabelleComode()
{
    if (qApp->property("mdr_tabelle_comode").toBool())
        return;
    qApp->setProperty("mdr_tabelle_comode", true);
    qApp->installEventFilter(new TabelleComode(qApp));
    QFont f = qApp->font();
    f.setPointSizeF(f.pointSizeF() + 1.5);
    QApplication::setFont(f, "QTableView");
}

// ---------------------------------------------------------------------------
// Menu laterale
// ---------------------------------------------------------------------------

SchedeLaterali::SchedeLaterali(QWidget* parent)
    : QTabWidget(parent)
{
    setTabBar(new BarraLaterale(this));
    setTabPosition(QTabWidget::West);
    setDocumentMode(true);
}

void SchedeLaterali::impostaIcona(int indice, const QString& nome)
{
    tabBar()->setTabData(indice, nome);
}

void SchedeLaterali::impostaGruppo(int indice, const QString& titolo)
{
    static_cast<BarraLaterale*>(tabBar())->impostaGruppo(indice, titolo);
}

void SchedeLaterali::resizeEvent(QResizeEvent* e)
{
    static_cast<BarraLaterale*>(tabBar())->rifaiAltezze();
    QTabWidget::resizeEvent(e);
}

BarraLaterale::BarraLaterale(QWidget* parent)
    : QTabBar(parent)
{
    setMouseTracking(true);
    setExpanding(false);
    setUsesScrollButtons(true);
    setDrawBase(false);
}

void BarraLaterale::impostaGruppo(int indice, const QString& titolo)
{
    m_gruppi.insert(indice, titolo);
}

QString BarraLaterale::titoloSopra(int indice) const
{
    const QString gruppo = m_gruppi.value(indice);
    if (gruppo.isEmpty() || !isTabVisible(indice))
        return {};
    int visibili = 0;
    for (int i = 0; i < count(); ++i) {
        visibili += isTabVisible(i);
        if (i < indice && isTabVisible(i) && m_gruppi.value(i) == gruppo)
            return {};
    }
    return visibili > 6 ? gruppo : QString();
}

int BarraLaterale::altezzaVoce() const
{
    int voci = 0, titoli = 0;
    for (int i = 0; i < count(); ++i) {
        voci += isTabVisible(i);
        titoli += !titoloSopra(i).isEmpty();
    }
    const int spazio = parentWidget() ? parentWidget()->height() : 0;
    const int minima = std::max(34, fontMetrics().height() + 16);
    return std::clamp((spazio - titoli * kAltezzaTitolo) / std::max(1, voci), minima, std::max(minima, 42));
}

void BarraLaterale::rifaiAltezze()
{
    if (altezzaVoce() == m_altezza)
        return;
    m_altezza = altezzaVoce();
    QEvent e(QEvent::StyleChange);   // QTabBar ricalcola la posizione delle voci
    QApplication::sendEvent(this, &e);
}

int BarraLaterale::voceIn(const QPoint& punto) const
{
    const int i = tabAt(punto);
    return i >= 0 && !titoloSopra(i).isEmpty() && punto.y() < tabRect(i).top() + kAltezzaTitolo ? -1 : i;
}

void BarraLaterale::mousePressEvent(QMouseEvent* e)
{
    if (voceIn(e->position().toPoint()) < 0)
        return;   // sul titolo di un gruppo non succede niente
    QTabBar::mousePressEvent(e);
}

QSize BarraLaterale::tabSizeHint(int index) const
{
    QFont f = font();
    f.setWeight(QFont::DemiBold);
    const int testo = QFontMetrics(f).horizontalAdvance(tabText(index));
    return {std::max(160, 52 + testo + 12), altezzaVoce() + (titoloSopra(index).isEmpty() ? 0 : kAltezzaTitolo)};
}

void BarraLaterale::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto& c = coloriAttuali();
    p.fillRect(rect(), c.superficieAlta);
    p.setPen(c.bordo);
    p.drawLine(rect().topRight(), rect().bottomRight());
    for (int i = 0; i < count(); ++i) {
        if (!isTabVisible(i))
            continue;
        QRect voce = tabRect(i);
        if (const QString titolo = titoloSopra(i); !titolo.isEmpty()) {
            QFont f = font();
            f.setPointSizeF(f.pointSizeF() * 0.88);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(c.testoSecondario);
            p.drawText(QRect(voce.left() + 20, voce.top(), voce.width() - 24, kAltezzaTitolo - 3),
                       Qt::AlignBottom | Qt::AlignLeft, titolo);
            voce.setTop(voce.top() + kAltezzaTitolo);
        }
        const QRect r = voce.adjusted(6, 2, -6, -2);
        const bool scelta = i == currentIndex();
        const bool attiva = isTabEnabled(i);
        if (scelta) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.primarioTenue);
            p.drawRoundedRect(r, 7, 7);
            p.setBrush(c.primario);
            p.drawRoundedRect(QRect(r.left(), r.top() + 7, 4, r.height() - 14), 2, 2);
        } else if (i == m_sopra && attiva) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.primarioTenue.lighter(104));
            p.drawRoundedRect(r, 7, 7);
        }
        const QColor colore = !attiva ? c.bordo.darker(115) : scelta ? c.primario : c.testoSecondario;
        const QString icona = tabData(i).toString();
        const int lato = 22;
        if (!icona.isEmpty())
            p.drawPixmap(r.left() + 14, r.center().y() - lato / 2, iconaMenu(icona, colore, 2 * lato).pixmap(lato, lato));
        QFont f = font();
        f.setWeight(scelta ? QFont::DemiBold : QFont::Normal);
        p.setFont(f);
        p.setPen(!attiva ? c.bordo.darker(115) : scelta ? c.primario : c.testo);
        p.drawText(r.adjusted(48, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, tabText(i));
    }
}

void BarraLaterale::mouseMoveEvent(QMouseEvent* e)
{
    const int sopra = voceIn(e->position().toPoint());
    if (sopra != m_sopra) {
        m_sopra = sopra;
        update();
    }
    QTabBar::mouseMoveEvent(e);
}

void BarraLaterale::leaveEvent(QEvent* e)
{
    m_sopra = -1;
    update();
    QTabBar::leaveEvent(e);
}

} // namespace mdr
