#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace mdr {

// File delle fatture elettroniche vecchie (Aruba, SystemApp) da caricare nell'archivio storico.

// Contenuto di un file .p7m (CAdES, anche in base64): l'XML firmato, o vuoto se non si trova.
QByteArray xmlDaP7m(const QByteArray& p7m);

// Testo dell'XML secondo il suo encoding (BOM o dichiarazione: UTF-8, ISO-8859-1, windows-1252),
// senza dichiarazione. Vuoto se il file non sembra XML.
QString testoXml(const QByteArray& dati);

// XML di una fattura da un file qualsiasi della cartella (.xml o .p7m), o vuoto se non lo è.
QString xmlFatturaDaFile(const QString& nomeFile, const QByteArray& dati);

// File da provare in una cartella (e sottocartelle): .xml e .p7m, in ordine di nome.
QStringList fileFatture(const QString& cartella);

// Fattura in HTML leggibile e stampabile: parti, documento, righe, riepilogo IVA, pagamento.
QString fatturaHtml(const QString& xml);

} // namespace mdr
