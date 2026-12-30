#pragma once

#include <QString>
#include <QUrl>

namespace mdr {

// Avvia installazione/aggiorna.ps1 (copiato accanto al programma da Installa.bat) per installare
// lo zip già verificato. Lo script aspetta che la cassa si chiuda: dopo il successo il chiamante
// deve chiudere il programma. Restituisce false con il motivo se non si può (es. versione di
// sviluppo, non installata).
bool avviaInstallazioneAggiornamento(const QString& zip, const QString& versione, const QString& cartellaDati,
                                     QString* errore = nullptr);

// Il programma è stato avviato da aggiorna.ps1 per provare la nuova versione: conferma che
// l'avvio è riuscito (file <dati>/avvio_ok), altrimenti lo script ripristina la precedente.
void confermaAvvioRiuscito(const QString& cartellaDati);

// L'altro programma (mdr-gestione per la cassa e viceversa) è aperto su questo PC: l'aggiornamento
// sostituisce entrambi, quindi va chiuso prima. nome: il nome da mostrare.
bool altroProgrammaAperto(QString* nome = nullptr);

// Su questo PC c'è il server del negozio (attività pianificata "MDR Server"): l'aggiornamento
// riguarda anche il server e lo si avvia solo col tasto, perché Windows chiede il permesso.
bool pcDelServer();
void impostaPcDelServer(bool si);   // per i test

// Una cassa non deve passare a una versione più nuova del server: le mancherebbero le funzioni del
// database. true se la versione si può installare; altrimenti motivo dice perché si aspetta.
bool serverPronto(const QString& versione, const QUrl& server, QString* motivo = nullptr);

// All'avvio: se c'è un aggiornamento scaricato e verificato, l'altro programma è chiuso e il server
// è già alla versione nuova, lo installa. Mai sul PC del server (vedi pcDelServer).
// true = il programma deve uscire subito (aggiorna.ps1 lo riavvia).
bool installaSePronto(const QString& cartellaDati, const QUrl& server);

// Com'è andato l'ultimo aggiornamento (lasciato da aggiorna.ps1): si legge una volta sola.
// Vuoto = niente da dire.
QString esitoAggiornamento(const QString& cartellaDati, bool* riuscito);

} // namespace mdr
