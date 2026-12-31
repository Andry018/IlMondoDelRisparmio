#pragma once

#include "finestrabase.h"

class QLabel;
class QPushButton;
#include <QDate>

class QFrame;
class QStackedWidget;
class QTimer;

namespace mdr {

class CercaOvunque;
class PaginaAccesso;
class VistaArticoli;
class VistaArticoliServer;
class VistaClienti;
class VistaCruscotto;
class VistaEtichette;
class VistaOrdini;
class VistaFatture;
class VistaFornitori;
class VistaNegozio;
class VistaOperatori;
class VistaPalmare;
class VistaPromozioni;
class VistaChiusure;
class VistaMagazzino;
class VistaReport;
class VistaResi;
class VistaServer;

// Finestra di mdr-gestione: anagrafiche e amministrazione. Non emette scontrini e non usa il
// registratore, quindi può girare su qualsiasi PC accanto a mdr-cassa.
//
// Con un server configurato all'apertura c'è solo la schermata di accesso (si tocca il nome): le schede
// compaiono dopo. Le schede che lavorano sul server si abilitano solo con un accesso valido e un ruolo adatto
// (ruolo_corrente): amministratore e responsabile tutto, magazziniere solo il magazzino.
class FinestraGestione : public FinestraBase {
    Q_OBJECT

public:
    FinestraGestione(ArchivioLocale& archivio, Impostazioni impostazioni, QString fileImpostazioni,
                     QString infoPostazione, QWidget* parent = nullptr);

    VistaArticoli* articoli() const { return m_articoli; }
    QString ruolo() const { return m_ruolo; }

    // Anno che si sta guardando; 0 = quello in corso. Negli anni passati restano solo le schede da
    // consultare (vendite, fatture, chiusure), senza i tasti che cambiano qualcosa.
    int anno() const { return m_anno; }
    void impostaAnno(int anno);
    // È passata la mezzanotte col programma aperto (a Capodanno compare l'anno nuovo).
    void giornoNuovo(const QDate& oggi);

    // Ricontrolla login e ruolo sul server e abilita le schede (anche per i test).
    void verificaAccesso();

    // Il server del negozio è appena stato avviato su questo PC (avviaServerLocale): finché non
    // risponde si riprova l'accesso ogni 3 secondi, per al massimo due minuti.
    void attendiServer();
    // Su questo PC il server del negozio non è installato (manca l'attività "MDR Server"): se il
    // server configurato è questo PC e non risponde, il messaggio lo dice.
    void serverLocaleAssente();

signals:
    void accessoVerificato(const QString& ruolo);

protected:
    void impostazioniApplicate(const Impostazioni& imp) override;
    void sincronizzazioneTerminata(bool ok, int inviate, int articoli) override;
    void schedaAttivata(QWidget* scheda) override;

private:
    void abilita(const QString& ruolo, const QString& messaggio);
    void sondaServer();      // dalla schermata di accesso: il server risponde? (senza essere collegati)
    void serverSondato(bool risponde);
    void mostraAccesso();    // schermata con i nomi al posto delle schede
    void ricordaNomi(QStringList nomi);   // da toccare alla prossima apertura (accesso/nomi nel file .ini)
    void leggiAnni();        // dal primo anno con vendite o fatture a oggi (accesso/primo_anno nel file .ini)
    void apriTrovato(const QString& tipo, const QJsonObject& riga);   // risultato di CercaOvunque
    void mostraAnni();
    void aggiornaAvvisi();   // "Magazzino (N)": fatture in entrata e carichi da approvare

    VistaCruscotto* m_cruscotto = nullptr;             // prima scheda: giornata e cose da fare
    VistaArticoli* m_articoli = nullptr;               // senza server: archivio locale
    VistaArticoliServer* m_articoliServer = nullptr;   // con server
    QStackedWidget* m_paginaArticoli = nullptr;
    VistaFatture* m_fatture = nullptr;
    VistaClienti* m_clienti = nullptr;
    VistaFornitori* m_fornitori = nullptr;
    VistaOperatori* m_operatori = nullptr;   // solo amministratore
    VistaNegozio* m_negozio = nullptr;
    VistaMagazzino* m_magazzino = nullptr;
    VistaEtichette* m_etichette = nullptr;
    VistaOrdini* m_ordini = nullptr;   // ordini ai fornitori (anche il magazziniere)
    VistaPromozioni* m_promozioni = nullptr;
    VistaReport* m_report = nullptr;
    VistaChiusure* m_chiusure = nullptr;
    VistaResi* m_resi = nullptr;
    VistaPalmare* m_palmare = nullptr;
    QList<VistaServer*> m_vistaServer;
    QStackedWidget* m_pila = nullptr;        // schermata di accesso | schede
    PaginaAccesso* m_accesso = nullptr;
    RicercaServer* m_sonda = nullptr;
    QTimer* m_riprovaSonda = nullptr;
    bool m_sondaInCorso = false;
    bool m_soloImpostazioni = false;         // dall'accesso si è aperta la scheda Impostazioni
    QPushButton* m_esci = nullptr;
    QWidget* m_dentro = nullptr;             // avviso dell'anno passato + schede
    CercaOvunque* m_cerca = nullptr;         // sopra le schede, dopo l'accesso
    QFrame* m_avvisoAnno = nullptr;
    QLabel* m_testoAnno = nullptr;
    QPushButton* m_tornaAnno = nullptr;
    QPushButton* m_tastoAnno = nullptr;      // in basso: "Anno 2026", per cambiarlo senza uscire
    int m_anno = 0;
    QDate m_oggi = QDate::currentDate();
    int m_primoAnno = 0;                     // 0 = non si sa ancora
    QLabel* m_statoAccesso = nullptr;
    QString m_ruolo;
    QString m_email;
    QStringList m_nomi;              // chi entra in gestione, per quanto ne sa questo PC
    QString m_nomeScritto;           // con cui si è chiesto l'accesso: può essere il vecchio nome utente
    int m_attesaServer = 0;          // tentativi rimasti mentre il server locale si avvia
    bool m_nonRaggiungibile = false; // ultimo controllo: server che non risponde
    bool m_serverLocaleAssente = false;
    bool serverSuQuestoPc() const;   // il server delle impostazioni è questo PC (127.0.0.1 o un suo IP)
};

} // namespace mdr
