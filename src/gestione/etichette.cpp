#include "etichette.h"

#include "core/barcode.h"

#include <QFontMetricsF>
#include <QLocale>
#include <QPageLayout>
#include <QPageSize>
#include <QPagedPaintDevice>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace mdr {

namespace {

// Codifiche EAN: L (dispari), G (pari), R; parità della prima metà decisa dalla prima cifra.
const char* const codiciL[10] = {"0001101", "0011001", "0010011", "0111101", "0100011",
                                 "0110001", "0101111", "0111011", "0110111", "0001011"};
const char* const parita[10] = {"LLLLLL", "LLGLGG", "LLGGLG", "LLGGGL", "LGLLGG",
                                "LGGLLG", "LGGGLL", "LGLGLG", "LGLGGL", "LGGLGL"};

QString codiceL(int cifra) { return QString::fromLatin1(codiciL[cifra]); }

QString codiceR(int cifra)
{
    QString s = codiceL(cifra);
    for (auto& c : s)
        c = c == QLatin1Char('0') ? QLatin1Char('1') : QLatin1Char('0');
    return s;
}

QString codiceG(int cifra)
{
    QString r = codiceR(cifra);
    std::reverse(r.begin(), r.end());
    return r;
}

QString normalizzato(const QString& codice)
{
    const QString c = codice.trimmed();
    if (c.size() == 12)
        return QLatin1Char('0') + c;   // UPC-A come EAN-13
    return c;
}

QString unitaPrezzo(const QString& unita)
{
    if (unita == QLatin1String("KG"))
        return QStringLiteral("al kg");
    if (unita == QLatin1String("LT"))
        return QStringLiteral("al litro");
    if (unita == QLatin1String("MT"))
        return QStringLiteral("al metro");
    return {};
}

// A4 intero, senza margini: le misure delle etichette partono dall'angolo del foglio
QPageLayout foglioA4()
{
    QPageLayout l(QPageSize(QPageSize::A4), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter,
                  QMarginsF(0, 0, 0, 0));
    l.setMode(QPageLayout::FullPageMode);
    return l;
}

// Il carattere più grande (fino a "massimo") con cui il testo sta nel riquadro in quelle righe
QFont carattereCheEntra(QFont f, const QString& testo, const QRectF& r, int righe, double massimo)
{
    int punti = std::max(4, int(std::min(massimo, r.height() / righe)));
    for (;; --punti) {
        f.setPixelSize(punti);
        const QFontMetricsF m(f);
        if (punti <= 4)
            return f;
        const QRectF serve = m.boundingRect(QRectF(0, 0, r.width(), 1e6), Qt::TextWordWrap, testo);
        if (serve.height() <= r.height() && serve.width() <= r.width())
            return f;
    }
}

// Descrizione, prezzo e codice a barre uno sotto l'altro
void disegnaInColonna(QPainter& p, const QRectF& r, const Etichetta& e, double perMm)
{
    p.save();
    p.setPen(Qt::black);
    const double bordo = std::clamp(std::min(r.width(), r.height()) * 0.06, perMm, 5 * perMm);
    const QRectF dentro = r.adjusted(bordo, bordo, -bordo, -bordo);
    const bool alta = r.height() > r.width() * 0.8;
    const double h = dentro.height();
    const QRectF nome(dentro.left(), dentro.top(), dentro.width(), h * (alta ? 0.32 : 0.27));
    // Barre: non più alte di quanto serve, le etichette grandi lasciano il posto al prezzo
    const double altoBarre = std::min(h * (alta ? 0.3 : 0.36), dentro.width() * 0.6);
    const QRectF barre(dentro.left(), dentro.bottom() - altoBarre, dentro.width(), altoBarre);

    QFont f = p.font();
    f.setBold(true);
    const QString descrizione = e.descrizione.toUpper();
    f = carattereCheEntra(f, descrizione, nome, 1, r.width() * 0.09);
    p.setFont(f);
    p.drawText(nome, Qt::AlignHCenter | (alta ? Qt::AlignTop : Qt::AlignVCenter) | Qt::TextWordWrap, descrizione);

    const QString unita = unitaPrezzo(e.unita);
    const QString prezzo = QStringLiteral("€. %1").arg(e.prezzo.toString());
    QRectF zona(dentro.left(), nome.bottom(), dentro.width(), barre.top() - nome.bottom());
    if (!unita.isEmpty()) {
        QFont fu = f;
        fu.setBold(false);
        fu.setPixelSize(std::max(4, int(zona.height() * 0.2)));
        p.setFont(fu);
        const double alto = QFontMetricsF(fu).height();
        p.drawText(QRectF(zona.left(), zona.bottom() - alto, zona.width(), alto), Qt::AlignCenter, unita);
        zona.setBottom(zona.bottom() - alto);
    }
    QFont fp = f;
    fp.setPixelSize(std::max(5, int(zona.height() * 0.78)));
    while (fp.pixelSize() > 5 && QFontMetricsF(fp).horizontalAdvance(prezzo) > zona.width())
        fp.setPixelSize(fp.pixelSize() - 1);
    p.setFont(fp);
    p.drawText(zona, Qt::AlignCenter | Qt::TextDontClip, prezzo);
    if (!disegnaEan(p, barre, e.barcode, true)) {
        f.setBold(false);
        f.setPixelSize(std::max(4, int(f.pixelSize() * 0.7)));   // conta il prezzo
        p.setFont(f);
        p.drawText(barre, Qt::AlignCenter, QStringLiteral("Cod. %1").arg(e.codice));
    }
    p.restore();
}

} // namespace

QRectF FormatoEtichette::posizioneMm(int indice) const
{
    const int riga = indice / colonne;
    const int colonna = indice % colonne;
    return {margineSinistro + colonna * (larghezza + spazioOrizzontale), margineAlto + riga * (altezza + spazioVerticale),
            larghezza, altezza};
}

const QList<FormatoEtichette>& formatiEtichette()
{
    static const QList<FormatoEtichette> elenco{
        // Otto righe e non nove: i bordi del foglio la stampante non li raggiunge
        {QStringLiteral("Scaffale 3×8 — 60×33 mm (24 per foglio)"), 3, 8, 60, 33, 15, 16.5},
        {QStringLiteral("A4 2×6 — 105×48 mm (12 per foglio)"), 2, 6, 105, 48, 0, 4.5},
        {QStringLiteral("A4 3×4 — 63,5×72 mm (12 per foglio)"), 3, 4, 63.5, 72, 7.25, 4.5, 2.5, 0},
        {QStringLiteral("A4 3×8 — 70×37 mm (24 per foglio)"), 3, 8, 70, 37, 0, 0.5},
        {QStringLiteral("A4 3×7 — 70×42,3 mm (21 per foglio)"), 3, 7, 70, 42.3, 0, 0.45},
        {QStringLiteral("A4 4×10 — 52,5×29,7 mm (40 per foglio)"), 4, 10, 52.5, 29.7, 0, 0},
        {QStringLiteral("A4 5×13 — 38,1×21,2 mm (65 per foglio)"), 5, 13, 38.1, 21.2, 4.75, 10.7, 2.5, 0},
        {QStringLiteral("A4 2×7 — 105×42,3 mm (14 per foglio)"), 2, 7, 105, 42.3, 0, 0.45},
    };
    return elenco;
}

FormatoEtichette formatoSuMisura(double larghezza, double altezza, double spazioOrizzontale, double spazioVerticale)
{
    constexpr double largo = 210, alto = 297;
    larghezza = std::clamp(larghezza, 10.0, largo);
    altezza = std::clamp(altezza, 10.0, alto);
    // Un centesimo di tolleranza: 3 da 70 mm stanno in 210
    const int colonne = std::max(1, int((largo + spazioOrizzontale + 0.01) / (larghezza + spazioOrizzontale)));
    const int righe = std::max(1, int((alto + spazioVerticale + 0.01) / (altezza + spazioVerticale)));
    const double sinistra = (largo - colonne * larghezza - (colonne - 1) * spazioOrizzontale) / 2;
    const double sopra = (alto - righe * altezza - (righe - 1) * spazioVerticale) / 2;
    const QLocale it(QLocale::Italian);
    auto mm = [&it](double v) { return it.toString(v, 'f', QLocale::FloatingPointShortest); };
    return {QStringLiteral("Su misura %1×%2 mm (%3 per foglio)").arg(mm(larghezza), mm(altezza)).arg(colonne * righe),
            colonne, righe, larghezza, altezza, std::max(0.0, sinistra), std::max(0.0, sopra), spazioOrizzontale, spazioVerticale};
}

QString moduliEan(const QString& codice)
{
    const QString c = normalizzato(codice);
    if ((c.size() != 13 && c.size() != 8) || !barcodeValido(c))
        return {};
    for (const QChar ch : c)
        if (!ch.isDigit())
            return {};
    auto cifra = [&](int i) { return c[i].digitValue(); };
    QString m = QStringLiteral("101");
    if (c.size() == 13) {
        const QString p = QString::fromLatin1(parita[cifra(0)]);
        for (int i = 1; i <= 6; ++i)
            m += p[i - 1] == QLatin1Char('L') ? codiceL(cifra(i)) : codiceG(cifra(i));
        m += QStringLiteral("01010");
        for (int i = 7; i <= 12; ++i)
            m += codiceR(cifra(i));
    } else {
        for (int i = 0; i < 4; ++i)
            m += codiceL(cifra(i));
        m += QStringLiteral("01010");
        for (int i = 4; i < 8; ++i)
            m += codiceR(cifra(i));
    }
    m += QStringLiteral("101");
    return m;
}

bool disegnaEan(QPainter& p, const QRectF& r, const QString& codice, bool centrato)
{
    const QString moduli = moduliEan(codice);
    if (moduli.isEmpty())
        return false;
    const QString c = normalizzato(codice);
    const bool ean13 = c.size() == 13;
    // 7 moduli di margine a sinistra (prima cifra dell'EAN-13), 3 a destra
    // Moduli di pixel interi (stampante, PDF): barre tutte uguali, lette meglio dagli scanner
    double modulo = r.width() / (moduli.size() + (ean13 ? 10 : 6));
    if (modulo >= 2)
        modulo = std::floor(modulo);
    const double larga = (moduli.size() + (ean13 ? 10 : 6)) * modulo;
    const double sinistra = r.left() + (centrato ? (r.width() - larga) / 2 : 0);
    const double x0 = std::round(sinistra + (ean13 ? 7 : 3) * modulo);
    const double altezzaCifre = r.height() * 0.22;
    const double barre = r.height() - altezzaCifre;
    auto guardia = [&](int i) {
        const int n = int(moduli.size());
        return i < 3 || i >= n - 3 || (i >= n / 2 - 2 && i <= n / 2 + 2);
    };
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    for (int i = 0; i < moduli.size(); ++i)
        if (moduli[i] == QLatin1Char('1'))
            p.drawRect(QRectF(x0 + i * modulo, r.top(), modulo, guardia(i) ? barre + altezzaCifre * 0.5 : barre));
    QFont f = p.font();
    f.setPixelSize(std::max(4, int(altezzaCifre * 0.95)));
    f.setBold(false);
    // Le cifre stanno fra le barre lunghe senza toccarle, anche con le barre strette
    while (f.pixelSize() > 4 && QFontMetricsF(f).horizontalAdvance(ean13 ? QStringLiteral("000000") : QStringLiteral("0000"))
                                    > (ean13 ? 38 : 25) * modulo)
        f.setPixelSize(f.pixelSize() - 1);
    p.setFont(f);
    p.setPen(Qt::black);
    const double sotto = r.top() + barre;
    auto testo = [&](double da, double a, const QString& t) {
        p.drawText(QRectF(da, sotto, a - da, altezzaCifre), Qt::AlignCenter, t);
    };
    if (ean13) {
        testo(sinistra, x0 - modulo, c.left(1));
        testo(x0 + 3 * modulo, x0 + 45 * modulo, c.mid(1, 6));
        testo(x0 + 50 * modulo, x0 + 92 * modulo, c.mid(7, 6));
    } else {
        testo(x0 + 3 * modulo, x0 + 31 * modulo, c.left(4));
        testo(x0 + 36 * modulo, x0 + 64 * modulo, c.mid(4, 4));
    }
    p.restore();
    return true;
}

QRectF disegnaBarre(QPainter& p, const QRectF& r, const QString& codice)
{
    const QString moduli = moduliEan(codice);
    if (moduli.isEmpty())
        return {};
    // Bianco ai lati: 10 moduli a sinistra e 4 a destra, dove c'è già il bordo dell'etichetta
    const int tutti = int(moduli.size()) + 14;
    double modulo = r.width() / tutti;
    if (modulo >= 2)
        modulo = std::floor(modulo);   // barre tutte uguali: lette meglio dagli scanner
    const double x0 = std::round(r.right() - (moduli.size() + 4) * modulo);
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    for (int i = 0; i < moduli.size(); ++i)
        if (moduli[i] == QLatin1Char('1'))
            p.drawRect(QRectF(x0 + i * modulo, r.top(), modulo, r.height()));
    p.restore();
    return {x0, r.top(), moduli.size() * modulo, r.height()};
}

void disegnaEtichetta(QPainter& p, const QRectF& r, const Etichetta& e, double perMm)
{
    p.save();
    QFont f = p.font();
    f.setFamilies({QStringLiteral("Verdana"), QStringLiteral("DejaVu Sans"), f.family()});
    p.setFont(f);
    if (r.height() > r.width() * 0.8) {
        disegnaInColonna(p, r, e, perMm);
        p.restore();
        return;
    }
    p.setPen(Qt::black);
    const double bordo = std::clamp(std::min(r.width(), r.height()) * 0.05, perMm, 4 * perMm);
    const QRectF dentro = r.adjusted(bordo, bordo, -bordo, -bordo);
    const double h = dentro.height(), w = dentro.width();
    auto carattere = [&f](double alto, bool grassetto) {
        QFont x = f;
        x.setBold(grassetto);
        x.setPixelSize(std::max(4, int(alto)));
        return x;
    };
    auto largo = [](const QFont& x, const QString& testo) { return QFontMetricsF(x).horizontalAdvance(testo); };
    auto stringi = [&](QFont& x, const QString& testo, double posto, int minimo) {
        while (x.pixelSize() > minimo && largo(x, testo) > posto)
            x.setPixelSize(x.pixelSize() - 1);
    };

    // Descrizione su una riga: se è lunga si stringe un po', poi si taglia
    const QRectF nome(dentro.left(), dentro.top(), w, h * 0.18);
    const QString descrizione = e.descrizione.simplified().toUpper();
    QFont fd = carattere(std::min(nome.height() * 0.78, w * 0.085), false);
    stringi(fd, descrizione, w, std::max(4, int(fd.pixelSize() * 0.72)));
    p.setFont(fd);
    p.drawText(nome, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
               QFontMetricsF(fd).elidedText(descrizione, Qt::ElideRight, w));

    // Prezzo grande
    const QRectF zona(dentro.left(), nome.bottom(), w, h * 0.42);
    const QString unita = unitaPrezzo(e.unita);
    const QFont fu = carattere(zona.height() * 0.27, false);
    const double perUnita = unita.isEmpty() ? 0 : largo(fu, unita) + perMm;
    const QString prezzo = QStringLiteral("€. %1").arg(e.prezzo.toString());
    QFont fp = carattere(zona.height() * 0.84, true);
    const double rientro = std::min(w * 0.04, 4 * perMm);
    stringi(fp, prezzo, w - rientro - perUnita, 5);
    p.setFont(fp);
    p.drawText(zona.adjusted(rientro, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine | Qt::TextDontClip, prezzo);
    if (!unita.isEmpty()) {
        p.setFont(fu);
        p.drawText(QRectF(zona.left() + rientro + largo(fp, prezzo) + perMm, zona.top(), perUnita, zona.height() * 0.86),
                   Qt::AlignLeft | Qt::AlignBottom | Qt::TextSingleLine | Qt::TextDontClip, unita);
    }

    // In basso a destra il codice a barre col numero sopra. Moduli fra 0,26 e 0,5 mm, se ci stanno
    const QRectF basso(dentro.left(), zona.bottom(), w, dentro.bottom() - zona.bottom());
    const QString barcode = !moduliEan(e.barcode).isEmpty() ? e.barcode.trimmed() : e.codice.trimmed();
    const int moduli = int(moduliEan(barcode).size());
    const QFont fn = carattere(basso.height() * 0.25, false);
    const double altoNumero = basso.height() * 0.3;
    double sinistraBarre = basso.right();
    if (moduli > 0) {
        const double larghe = std::min(w, std::clamp(w * 0.68, (moduli + 14) * 0.26 * perMm, (moduli + 14) * 0.5 * perMm));
        const QRectF barre = disegnaBarre(p, {basso.right() - larghe, basso.top() + altoNumero, larghe, basso.height() - altoNumero}, barcode);
        sinistraBarre = barre.left() - perMm * 0.7;
        QFont numero = fn;
        stringi(numero, barcode, barre.width(), 4);
        p.setFont(numero);
        p.drawText(QRectF(barre.left(), basso.top(), barre.width(), altoNumero), Qt::AlignCenter | Qt::TextSingleLine | Qt::TextDontClip, barcode);
        sinistraBarre = std::min(sinistraBarre, barre.center().x() - largo(numero, barcode) / 2);
    } else if (!e.codice.isEmpty()) {
        const QString testo = QStringLiteral("Cod. %1").arg(e.codice);
        QFont numero = fn;
        stringi(numero, testo, w * 0.6, 4);
        p.setFont(numero);
        p.drawText(basso, Qt::AlignRight | Qt::AlignBottom | Qt::TextSingleLine | Qt::TextDontClip, testo);
        sinistraBarre = basso.right() - largo(numero, testo);
    }

    // In basso a sinistra la data, se resta posto per leggerla
    if (e.data.isValid()) {
        const QString data = e.data.toString(QStringLiteral("dd/MM/yyyy"));
        QFont fg = carattere(basso.height() * 0.27, false);
        const double posto = sinistraBarre - basso.left() - perMm * 0.5;
        stringi(fg, data, posto, std::max(4, int(1.4 * perMm)));
        if (largo(fg, data) <= posto) {
            p.setFont(fg);
            p.drawText(QRectF(basso.left(), basso.top(), posto, basso.height() * 0.62), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine | Qt::TextDontClip, data);
        }
    }
    p.restore();
}

void stampaProvaFoglio(QPagedPaintDevice& dispositivo, const FormatoEtichette& formato)
{
    dispositivo.setPageLayout(foglioA4());
    QPainter p(&dispositivo);
    const double perMm = dispositivo.logicalDpiX() / 25.4;
    const double perMmY = dispositivo.logicalDpiY() / 25.4;
    QFont f = p.font();
    for (int i = 0; i < formato.perFoglio(); ++i) {
        const QRectF mm = formato.posizioneMm(i);
        const QRectF r(mm.left() * perMm, mm.top() * perMmY, mm.width() * perMm, mm.height() * perMmY);
        p.setPen(QPen(Qt::black, std::max(1.0, perMm * 0.2)));
        p.drawRect(r);
        // Croce al centro: si vede subito di quanto la stampa è spostata
        p.setPen(QPen(Qt::gray, std::max(1.0, perMm * 0.1)));
        p.drawLine(QPointF(r.center().x() - 3 * perMm, r.center().y()), QPointF(r.center().x() + 3 * perMm, r.center().y()));
        p.drawLine(QPointF(r.center().x(), r.center().y() - 3 * perMmY), QPointF(r.center().x(), r.center().y() + 3 * perMmY));
        f.setPixelSize(std::max(6, int(r.height() * 0.18)));
        p.setFont(f);
        p.setPen(Qt::black);
        p.drawText(r.adjusted(perMm, perMmY, -perMm, -perMmY), Qt::AlignLeft | Qt::AlignTop, QString::number(i + 1));
    }
    f.setPixelSize(int(3.5 * perMmY));
    p.setFont(f);
    p.drawText(QRectF(0, 0, 210 * perMm, 297 * perMmY).adjusted(5 * perMm, 0, -5 * perMm, -1 * perMmY),
               Qt::AlignBottom | Qt::AlignHCenter,
               QStringLiteral("Prova %1 — stampare al 100 per cento (senza «adatta alla pagina») e sovrapporre al foglio adesivo")
                   .arg(formato.nome));
}

int stampaEtichette(QPagedPaintDevice& dispositivo, const FormatoEtichette& formato, const QList<Etichetta>& etichette,
                    int salta, bool bordi)
{
    if (etichette.isEmpty())
        return 0;
    dispositivo.setPageLayout(foglioA4());
    QPainter p(&dispositivo);
    // Millimetri → punti del dispositivo; con una stampante l'origine è l'angolo della pagina
    // solo se la stampante lo consente (fullPage): il margine fisico resta comunque fuori
    const double perMm = dispositivo.logicalDpiX() / 25.4;
    const double perMmY = dispositivo.logicalDpiY() / 25.4;
    salta = std::clamp(salta, 0, formato.perFoglio() - 1);
    int fogli = 1;
    int posizione = salta;
    for (int i = 0; i < etichette.size(); ++i, ++posizione) {
        if (posizione == formato.perFoglio()) {
            dispositivo.newPage();
            ++fogli;
            posizione = 0;
        }
        const QRectF mm = formato.posizioneMm(posizione);
        const QRectF r(mm.left() * perMm, mm.top() * perMmY, mm.width() * perMm, mm.height() * perMmY);
        if (bordi) {
            p.setPen(QPen(QColor(150, 150, 150), perMm * 0.15));
            p.drawRect(r);
        }
        disegnaEtichetta(p, r, etichette[i], perMm);
    }
    return fogli;
}

} // namespace mdr
