#pragma once

#include "impostazioni.h"

#include "stile.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace mdr {

class Aggiornatore;
class ArchivioLocale;
class RicercaServer;
class Sincronizzatore;

// Configurazione della postazione, accesso al server e stato della sincronizzazione.
class VistaImpostazioni : public QWidget {
    Q_OBJECT

public:
    VistaImpostazioni(Postazione postazione, Impostazioni impostazioni, ArchivioLocale& archivio,
                      Sincronizzatore& sync, Aggiornatore& aggiornatore, QString infoPostazione,
                      QWidget* parent = nullptr);

    const Impostazioni& impostazioni() const { return m_imp; }
    void aggiorna();
    void log(const QString& riga);
    // Lo stesso server (stessa chiave) trovato a un altro indirizzo, es. il PC del server ha
    // cambiato IP: si cambia solo l'indirizzo, la sessione resta valida.
    void serverRitrovato(const QString& indirizzo);

signals:
    void temaScelto(TemaStile tema);   // gestione: vale subito (la cassa lo sceglie nella scheda Aspetto)
    void impostazioniCambiate(const Impostazioni& impostazioni);
    void installazioneRichiesta();
    void accessoRichiesto();   // gestione: tornare alla schermata con nome e PIN

private:
    void salva();
    void cercaServer();
    void accedi();           // gestione: nome e PIN; cassa: DialogoCollegaCassa
    void esci();
    void aggiornaCampiRt();
    void provaRegistratore();
    QWidget* creaSchedaRegistratore(QWidget* parent);
    QString testoPagamentiRt() const;   // dalle tabelle della scheda Registratore, es. "contanti=1; carta=3"
    QString testoAliquoteRt() const;
    void provaStampa();
    static bool indirizzoRtValido(const QString& indirizzo);

    Postazione m_postazione;
    Impostazioni m_imp;
    ArchivioLocale& m_archivio;
    Sincronizzatore& m_sync;
    Aggiornatore& m_aggiornatore;

    QComboBox* m_rtConnessione = nullptr; // solo cassa
    QLineEdit* m_rtPorta = nullptr;
    QLineEdit* m_rtIndirizzo = nullptr;
    QLineEdit* m_rtUtente = nullptr;
    QLineEdit* m_rtPassword = nullptr;
    QTableWidget* m_rtPagamenti = nullptr;   // pagamento | n. sul registratore | index
    QTableWidget* m_rtAliquote = nullptr;    // aliquota | codice IVA sul registratore
    QCheckBox* m_rtModalitaProva = nullptr;
    QLineEdit* m_server = nullptr;
    QLineEdit* m_apiKey = nullptr;
    QLabel* m_statoServer = nullptr;
    RicercaServer* m_ricerca = nullptr;
    QPushButton* m_rtProvaStampa = nullptr;
    QPushButton* m_accedi = nullptr;
    QPushButton* m_esci = nullptr;
    QPushButton* m_sincronizza = nullptr;
    QLabel* m_statoAccesso = nullptr;
    QLabel* m_info = nullptr;
    QTableWidget* m_reparti = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QString m_infoPostazione;
    QLineEdit* m_repository = nullptr;
    QLineEdit* m_tokenAggiornamenti = nullptr;
    QLabel* m_statoAggiornamenti = nullptr;
    QPushButton* m_controlla = nullptr;
    QPushButton* m_installa = nullptr;
    void aggiornaStatoAggiornamenti();
};

} // namespace mdr
