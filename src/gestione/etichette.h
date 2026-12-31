#pragma once

#include "core/money.h"

#include <QDate>
#include <QList>
#include <QRectF>
#include <QString>

class QPainter;
class QPagedPaintDevice;

namespace mdr {

// Etichetta prezzo da scaffale.
struct Etichetta {
    QString descrizione;
    QString codice;
    QString barcode;          // EAN-13/EAN-8 (anche 12 cifre UPC-A); altro: si stampa solo il codice
    Money prezzo;             // IVA inclusa
    QString unita = QStringLiteral("PZ");   // KG, LT, MT: prezzo "al kg", "al litro"...
    QDate data = QDate::currentDate();      // in basso a sinistra; non valida = niente
};

// Foglio di etichette adesive A4: misure in millimetri.
struct FormatoEtichette {
    QString nome;
    int colonne;
    int righe;
    double larghezza, altezza;           // di una etichetta
    double margineSinistro, margineAlto;
    double spazioOrizzontale = 0, spazioVerticale = 0;

    int perFoglio() const { return colonne * righe; }
    QRectF posizioneMm(int indice) const;   // indice nel foglio, per righe
};
const QList<FormatoEtichette>& formatiEtichette();
// Misure scelte a mano: quante ne stanno su un A4 (almeno una), centrate sul foglio.
FormatoEtichette formatoSuMisura(double larghezza, double altezza, double spazioOrizzontale = 0, double spazioVerticale = 0);
// Sotto questa larghezza (mm) le barre di un EAN-13 escono troppo fitte per molti lettori
constexpr double kLarghezzaMinimaEan = 32;

// Moduli dell'EAN ("1" barra, "0" spazio): 95 per EAN-13 (e UPC-A con lo 0 davanti), 67 per
// EAN-8. Vuoto se il codice non è un EAN valido.
QString moduliEan(const QString& codice);

// Disegna l'etichetta nel rettangolo (coordinate del dispositivo, "perMm" punti per millimetro).
// Descrizione su una riga, sotto il prezzo grande, in basso la data e a destra le barre col numero
// sopra, come le etichette già in negozio. I caratteri si adattano alle misure; se è più alta che
// larga va tutto al centro, uno sotto l'altro.
void disegnaEtichetta(QPainter& p, const QRectF& r, const Etichetta& e, double perMm);
// Barre e cifre; false se il codice non è un EAN valido (non disegna nulla).
bool disegnaEan(QPainter& p, const QRectF& r, const QString& codice, bool centrato = false);
// Solo le barre, alte uguali, a destra nel riquadro (margini bianchi compresi); restituisce dove sono,
// vuoto se il codice non è un EAN valido.
QRectF disegnaBarre(QPainter& p, const QRectF& r, const QString& codice);

// Tutte le etichette sui fogli del dispositivo (stampante o PDF), saltando le prime "salta"
// posizioni del primo foglio (foglio già in parte usato). Restituisce i fogli usati.
int stampaEtichette(QPagedPaintDevice& dispositivo, const FormatoEtichette& formato, const QList<Etichetta>& etichette,
                    int salta = 0, bool bordi = false);

// Pagina di prova su carta normale: il contorno di ogni etichetta del formato, numerata, con
// le misure. Messa controluce sopra un foglio adesivo dice se il formato è quello giusto e se
// la stampante sposta la stampa (margini).
void stampaProvaFoglio(QPagedPaintDevice& dispositivo, const FormatoEtichette& formato);

} // namespace mdr
