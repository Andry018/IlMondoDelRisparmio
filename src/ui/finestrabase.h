#pragma once

#include "impostazioni.h"
#include "locale/ricercaserver.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>

class QLabel;
class QPushButton;
class QTabWidget;
class QTimer;

namespace mdr {

class Aggiornatore;
class ClientServer;
class ArchivioLocale;
class Sincronizzatore;
class VistaImpostazioni;

// Parte comune delle finestre di mdr-cassa e mdr-gestione: schede, sincronizzazione col server,
// scheda Impostazioni in fondo e stato del server nella barra in basso.
//
// La finestra derivata aggiunge le sue schede con aggiungiScheda() e chiama completa() alla fine
// del proprio costruttore.
class FinestraBase : public QMainWindow {
    Q_OBJECT

public:
    FinestraBase(Postazione postazione, ArchivioLocale& archivio, Impostazioni impostazioni,
                 QString fileImpostazioni, QString infoPostazione, QWidget* parent = nullptr);

    Aggiornatore* aggiornatore() const { return m_aggiornatore; }

protected:
    const QString& fileImpostazioni() const { return m_fileImpostazioni; }
    // icona: nome per iconaMenu (stile.h), es. "magazzino"
    void aggiungiScheda(QWidget* vista, const QString& titolo, const QString& icona = {}, const QString& gruppo = {});
    void completa();
    void sincronizzaPresto();

    // Agganci per la finestra derivata.
    virtual void impostazioniApplicate(const Impostazioni&) {}
    virtual void sincronizzazioneTerminata(bool /*ok*/, int /*inviate*/, int /*articoli*/) {}
    virtual void schedaAttivata(QWidget*) {}
    virtual void aggiornaStato();
    // Server non raggiungibile: lo cerca in rete (stessa chiave, altro indirizzo) e, se lo trova,
    // aggiorna l'indirizzo da solo. Al massimo una ricerca ogni intervalloRicercaMs.
    void ritrovaServer();
    // La finestra derivata può rimandare l'installazione (es. scontrino aperto).
    virtual bool puoInstallareAggiornamento(QString* /*motivo*/) { return true; }

    // Se c'è un aggiornamento pronto chiede se installarlo subito (es. dopo la chiusura Z).
    void proponiAggiornamento();
    // giaChiesto: l'utente ha già risposto Sì a proponiAggiornamento.
    void installaAggiornamento(bool giaChiesto = false);

    ArchivioLocale& archivio() const { return m_archivio; }
    Sincronizzatore& sync() const { return *m_sync; }
    ClientServer& client() const;   // sessione col server, condivisa con la sincronizzazione
    VistaImpostazioni* vistaImpostazioni() const { return m_impostazioni; }
    QTabWidget* schede() const { return m_schede; }

    void changeEvent(QEvent* e) override;   // cambio di stile: icone delle schede del colore nuovo

private:
    void applica(const Impostazioni& imp);
    bool confermaInstallazione();
    void mostraEsitoAggiornamento();
    void ricercaFinita(const QList<ServerTrovato>& trovati);

    ArchivioLocale& m_archivio;
    // Cassa: resta collegata da un'accensione all'altra. Gestione: nome e PIN a ogni apertura,
    // quindi il token di rinnovo non si scrive nel file delle impostazioni.
    bool m_ricordaSessione;
    Impostazioni m_impIniziali;
    QString m_fileImpostazioni;
    Sincronizzatore* m_sync = nullptr;
    Aggiornatore* m_aggiornatore = nullptr;

    QTabWidget* m_schede = nullptr;
    QHash<int, QString> m_iconeSchede;   // cassa: nome dell'icona di ogni scheda
    VistaImpostazioni* m_impostazioni = nullptr;
    QLabel* m_statoServer = nullptr;
    QPushButton* m_statoAggiornamento = nullptr;
    QTimer* m_periodico = nullptr;
    QTimer* m_presto = nullptr;
    QTimer* m_controlloAggiornamenti = nullptr;
    RicercaServer* m_ricerca = nullptr;
    QElapsedTimer m_ultimaRicerca;
};

} // namespace mdr
