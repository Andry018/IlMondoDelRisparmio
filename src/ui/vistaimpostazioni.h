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
class QTabWidget;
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
    // Cassa: riquadro "Registratore" della pagina Comandi (lo stato lo sa la finestra)
    void impostaStatoRegistratore(const QString& stato, const QString& dettaglio, bool bene);
    void log(const QString& riga);
    // Lo stesso server (stessa chiave) trovato a un altro indirizzo, es. il PC del server ha
    // cambiato IP: si cambia solo l'indirizzo, la sessione resta valida.
    void serverRitrovato(const QString& indirizzo);

signals:
    void temaScelto(TemaStile tema);   // gestione: vale subito (la cassa lo sceglie nella scheda Aspetto)
    void impostazioniCambiate(const Impostazioni& impostazioni);
    void installazioneRichiesta();
    void accessoRichiesto();   // gestione: tornare alla schermata con i nomi

private:
    void salva();
    void cercaServer();
    void accedi();           // gestione: il nome; cassa: DialogoCollegaCassa
    void esci();
    void aggiornaCampiRt();
    void provaRegistratore();
    void preparaGestione();
    void preparaCassa();     // pagine con scritte e tasti grandi, per il touch
    QWidget* creaGruppoServer(QWidget* parent);
    QWidget* creaGruppoReparti(QWidget* parent);
    QWidget* creaPaginaComandi(QWidget* parent);
    QWidget* creaPaginaServer(QWidget* parent);
    QWidget* creaPaginaRegistratore(QWidget* parent);
    QWidget* creaPaginaPagamenti(QWidget* parent);
    QWidget* creaPaginaAssistenza(QWidget* parent);
    QPushButton* tastoSalva(const QString& nome, QWidget* parent);
    void aggiornaCassa(bool configurato, bool autenticato, const QString& ultimoSync);
    void mostraEsito(const QString& testo, bool bene);   // riga in fondo, solo cassa
    void sincronizzaOra();
    void rimettiInCoda();
    void cambiaSchermo();    // da schermo intero a finestra e viceversa
    void riavvia();
    QString testoPagamentiRt() const;   // dalle tabelle della scheda Registratore, es. "contanti=1; carta=3"
    QString testoAliquoteRt() const;
    void provaStampa();
    void provaBarcode();     // trova il modo giusto stampando prove non fiscali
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
    QPushButton* m_rtProva = nullptr;
    QPushButton* m_rtProvaStampa = nullptr;
    QCheckBox* m_rtBarcode = nullptr;        // codice a barre in fondo allo scontrino
    QPushButton* m_rtProvaBarcode = nullptr;
    int m_modoBarcode = 0;                   // quello trovato con la prova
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

    // Solo cassa
    struct Riquadro { QLabel* stato = nullptr; QLabel* dettaglio = nullptr; };
    Riquadro m_riquadroServer, m_riquadroRt, m_riquadroCoda;
    static void scriviRiquadro(const Riquadro& r, const QString& stato, const QString& dettaglio, const QColor& colore);
    QTabWidget* m_schede = nullptr;
    QWidget* m_paginaServer = nullptr;
    QLabel* m_esito = nullptr;
    QPushButton* m_tastoProvaRt = nullptr;
    QPushButton* m_tastoProvaStampa = nullptr;
    QPushButton* m_tastoSchermo = nullptr;
    QPushButton* m_tastoRifiutate = nullptr;
    QList<QPushButton*> m_comandi;
    bool m_syncChiesta = false;
    bool m_aggiornamentoChiesto = false;
};

} // namespace mdr
