#pragma once

#include "stampantefiscale.h"

#include <QByteArray>
#include <QStringList>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QPair>
#include <QUrl>

#include <memory>
#include <optional>

class QNetworkAccessManager;

namespace mdr {

// Canale verso il registratore: il driver manda una richiesta XML e legge la risposta.
// Separato dal driver per provarlo con un registratore finto.
struct RispostaTrasporto {
    bool ricevuta = false;          // c'è una risposta da leggere
    bool forseEseguita = false;     // nessuna risposta, ma la richiesta può essere arrivata
    QByteArray corpo;
    QString errore;
};

class TrasportoRt {
public:
    virtual ~TrasportoRt() = default;
    virtual RispostaTrasporto invia(const QByteArray& xml, int attesaMs) = 0;
};

// Servizio web dei Custom RT di 3a generazione (K3-F RT e simili): POST su
// http://<indirizzo>/xml/printer.htm. L'indirizzo può avere la porta ("192.168.1.50:8080") e lo
// schema: "https://192.168.1.50" per i firmware che accettano solo HTTPS (porta 443). In HTTPS il
// certificato autofirmato del registratore è accettato (errori SelfSignedCertificate e
// HostNameMismatch); gli altri errori del certificato no.
// Utente e password facoltativi: se l'utente c'è, ogni richiesta porta "Authorization: Basic".
class TrasportoHttpCustom : public TrasportoRt {
public:
    explicit TrasportoHttpCustom(const QString& indirizzo, const QString& utente = {}, const QString& password = {});
    ~TrasportoHttpCustom() override;

    RispostaTrasporto invia(const QByteArray& xml, int attesaMs) override;
    QUrl url() const { return m_url; }
    // Utente e password nuovi: valgono dalla prossima richiesta (Impostazioni, senza riavviare la cassa).
    void impostaAccesso(const QString& utente, const QString& password);

private:
    QUrl m_url;
    QByteArray m_autorizzazione;   // "Basic ..." o vuoto
    std::unique_ptr<QNetworkAccessManager> m_rete;
};

// Avvolge un altro trasporto e scrive ogni richiesta e risposta in un file al giorno
// (<cartella>/rt-AAAAMMGG.log), per capire dopo cosa ha detto il registratore. I file più
// vecchi di "giorni" si cancellano all'avvio (contengono anche i codici fiscali dei clienti).
class TrasportoConRegistro : public TrasportoRt {
public:
    TrasportoConRegistro(std::unique_ptr<TrasportoRt> vero, QString cartella, int giorni = 30);

    RispostaTrasporto invia(const QByteArray& xml, int attesaMs) override;
    void nota(const QString& testo);   // riga di commento nel registro (es. "chiusura Z")
    QString fileDiOggi() const;

private:
    void scrivi(const QByteArray& testo);

    std::unique_ptr<TrasportoRt> m_vero;
    QString m_cartella;
};

// Risposta del registratore: <response success="true" status="0"><addInfo>...</addInfo></response>
// (o infoResp, zReportsResp...). I nodi foglia sono tenuti col loro percorso sotto la radice,
// es. "addInfo/fiscalDoc" o "addInfo/dailyTotals/vatSalesTickets/vat1/gross".
struct RispostaCustom {
    bool valida = false;
    QString radice;
    bool successo = false;
    int stato = 0;   // codice di errore del registratore, 0 = nessuno
    QList<QPair<QString, QString>> valori;

    // Primo nodo il cui percorso è "nome" o finisce con "/nome".
    QString valore(const QString& nome) const;
    bool contiene(const QString& nome) const;
};

RispostaCustom leggiRispostaCustom(const QByteArray& xml);
QString messaggioErroreCustom(int stato);

struct ConfigurazioneCustom;

// Aliquote programmate sul registratore, dalla risposta a getVatTotalsOnDemand
// (".../vatTotals/vatN/rate"): codice IVA (1-12) -> aliquota in centesimi di punto (2200 = 22%).
QMap<int, int> aliquoteDaRisposta(const RispostaCustom& r);
// "1 = 22%, 2 = 10%, 3 = 4%, 4 = 0%, 5 = 5%" (i primi 5 codici e gli altri non a zero).
QString descriviAliquote(const QMap<int, int>& programmate);
// Confronta l'IVA dei reparti del gestionale (numero reparto, aliquota) con le aliquote programmate
// sul registratore e con le impostazioni della cassa. Senza un codice impostato in cassa si
// suppone che il reparto N del registratore usi il codice IVA N. Ritorna gli avvisi (vuota = ok).
QStringList controllaAliquote(const QMap<int, int>& programmate, const QList<QPair<int, AliquotaIva>>& reparti,
                              const ConfigurazioneCustom& conf);

// Una riga della tabella IVA del registratore letta con getVatRate (manuale Web Services pag. 71).
// responseBuf = VATIDX (2) + VALUE (4, 2 interi e 2 decimali) + EXCODE (1, codice di esenzione)
// + PROGFLAG (1) + DESC (25). Le aliquote a 0% devono avere una natura (N1-N6) impostata dal
// tecnico, altrimenti le vendite esenti non sono dichiarate correttamente all'Agenzia.
struct RigaIvaRt {
    int codice = 0;            // 1-12
    int aliquota = 0;          // centesimi di punto
    QString esenzione;         // EXCODE così come arriva; vuoto o "0" = nessuna natura
    bool programmabile = false;
    QString descrizione;       // DESC, senza spazi finali
    bool haEsenzione() const;
};
std::optional<RigaIvaRt> rigaIvaDaBuffer(const QString& responseBuf);
// "Aliquota 4 (0%): esenzione 4 ESENTE ART.10" oppure "... nessuna natura di esenzione".
QString descriviEsenzione(const RigaIvaRt& r);
// Avvisi per le aliquote a 0% senza codice di esenzione (vuota = ok).
QStringList controllaEsenzioni(const QList<RigaIvaRt>& righe);
// Codici IVA a 0% fra le aliquote programmate (fra 1 e 5, più quelli impostati in cassa).
QList<int> codiciAZero(const QMap<int, int>& programmate, const ConfigurazioneCustom& conf);

// Totali della giornata dalla risposta a getDailyTotals (letti subito prima della Z).
TotaliChiusura totaliDaGiornalieri(const RispostaCustom& r);

// Corrispondenze con la programmazione del registratore, fatta dal rivenditore.
// paymentType: il numero della riga nella tabella "(520) Modalità pagamento" del registratore
// (K3-F del negozio: 1 contanti, 3 carta, 5 buono pasto, 6 sospeso, 8 digitale); 0 è rifiutato.
constexpr int kModiBarcode = 3;

struct ConfigurazioneCustom {
    QMap<TipoPagamento, int> pagamenti;   // tipo -> paymentType (1-30)
    QMap<QString, int> aliquote;          // "2200", "1000", "N2"... -> idVat; vuota = IVA dal reparto
    // Codice a barre in fondo allo scontrino: 0 = no, 1-kModiBarcode = come scriverlo (gli esempi in
    // giro non sono d'accordo: quale capisce il registratore lo dice provaBarcode, non fiscale).
    int barcode = 0;

    static ConfigurazioneCustom predefinita();
    // Testi delle impostazioni: "contanti=1;carta=3" e "2200=1;1000=2;N4=5".
    static ConfigurazioneCustom daTesto(const QString& pagamenti, const QString& aliquote);
    QString testoPagamenti() const;
    QString testoAliquote() const;
};

QString chiavePagamento(TipoPagamento t);   // "contanti", "carta", ...

// Controllo preventivo (dry-run) di uno scontrino contro i vincoli del protocollo XML della
// K3-F RT, senza mandare niente al registratore. In modalità prova si fa prima di ogni stampa:
// un errore qui è uno scontrino che il giorno vero il registratore rifiuterebbe (o registrerebbe
// diverso dal gestionale).
struct ValidazioneScontrino {
    QStringList errori;   // lo scontrino fiscale sarebbe rifiutato o sbagliato
    QStringList avvisi;   // uscirebbe, ma diverso da come è nel gestionale (testo tagliato, accenti)
    bool ok() const { return errori.isEmpty(); }
};
ValidazioneScontrino validaScontrinoCustom(const Carrello& carrello, const ConfigurazioneCustom& conf);

// Documento di simulazione: printerNotFiscal (manuale Web Services, "Non-fiscal receipt") con
// intestazione del registratore, righe, totale, pagamenti e taglio carta, tra due righe
// "*** SIMULAZIONE - NON FISCALE ***". Colonne del carattere "42 caratteri" (font 3) su carta da 80 mm.
constexpr int kColonneCarta80 = 42;
QStringList righeSimulazione(const Carrello& carrello, const ConfigurazioneCustom& conf, const QDateTime& quando,
                             int colonne = kColonneCarta80);
QByteArray xmlScontrinoSimulato(const Carrello& carrello, const ConfigurazioneCustom& conf, const QDateTime& quando);
// Documento NON fiscale di poche righe per "Prova stampa" (Impostazioni > Registratore).
QByteArray xmlProvaStampa(const QDateTime& quando);
// Documento NON fiscale con un codice a barre scritto in quel modo.
QByteArray xmlProvaBarcode(int modo, const QString& codice);

// Richieste XML (pubbliche per i test).
QByteArray xmlScontrino(const Carrello& carrello, const ConfigurazioneCustom& conf);
QByteArray xmlReso(const Carrello& righeRese, const RiferimentoDocumento& rif, const QString& matricolaPropria,
                   const ConfigurazioneCustom& conf, bool soloVerifica);
QByteArray xmlAnnullo(const RiferimentoDocumento& rif, const QString& matricolaPropria, bool soloVerifica);
QByteArray xmlComando(const QString& tag, const QList<QPair<QString, QString>>& attributi = {});
QByteArray xmlChiusuraZ();
QByteArray xmlRistampa();
QByteArray xmlNonFiscale(const QStringList& righe);

// Driver del registratore Custom con il protocollo XML. I numeri di documento e di
// azzeramento sono quelli restituiti dal registratore.
class StampanteCustomXml : public StampanteFiscale {
public:
    StampanteCustomXml(std::unique_ptr<TrasportoRt> trasporto, ConfigurazioneCustom conf,
                       QString matricolaNota = {});

    QString nome() const override { return QStringLiteral("Custom RT"); }
    QString matricola() const override { return m_matricola; }

    // getInfo: matricola, azzeramento corrente, stato fiscale. Va chiamata all'avvio.
    bool leggiInformazioni(QString* errore = nullptr, int attesaMs = 5000);
    QString descrizioneInformazioni() const { return m_informazioni; }
    // getInfo "simulation": SI = modalità addestramento, i documenti non sono fiscali.
    bool inAddestramento() const override { return m_addestramento; }
    // Modalità prova (Impostazioni > Registratore): vedi StampanteFiscale::modalitaProva.
    void impostaModalitaProva(bool attiva) { m_prova = attiva; }
    bool modalitaProva() const override { return m_prova; }

    EsitoFiscale stato() override;
    EsitoFiscale emettiDocumentoCommerciale(const Carrello& carrello) override;
    EsitoFiscale reso(const Carrello& righeRese, const RiferimentoDocumento& rif) override;
    EsitoFiscale annullo(const RiferimentoDocumento& rif) override;
    EsitoFiscale chiusuraGiornaliera() override;
    EsitoFiscale aperturaCassetto() override;
    EsitoFiscale ristampaUltimoDocumento() override;
    // Stampa di prova non fiscale (printerNotFiscal): non è uno scontrino e non entra nei
    // corrispettivi, si può fare anche col registratore in servizio. Solo per mdr-prova-rt.
    EsitoFiscale stampaNonFiscale(const QStringList& righe) override;
    // Aliquote programmate (codice IVA -> centesimi di punto), lette con getVatTotalsOnDemand.
    // Vuota se il registratore non risponde (e *errore dice perché).
    QMap<int, int> aliquoteProgrammate(QString* errore = nullptr);
    // Righe della tabella IVA (getVatRate) dei codici indicati; quelle che non rispondono si saltano.
    QList<RigaIvaRt> righeIva(const QList<int>& codici);

    // Prova di stampa con un documento NON fiscale (Impostazioni > Registratore). Senza risposta,
    // controlla se il registratore risponde almeno alle letture, per dire dove sta il problema.
    EsitoFiscale provaStampa(int attesaMs = 30000);
    // Codice a barre in un documento NON fiscale: ok = il registratore ha accettato il comando (che
    // sia uscito davvero lo vede chi guarda la carta).
    EsitoFiscale provaBarcode(int modo);
    int modoBarcode() const { return m_conf.barcode; }   // 0 anche se il registratore l'ha rifiutato

    // Risposta di uno scontrino persa e registratore che non risponde subito alla domanda "qual è
    // l'ultimo documento?": si richiede ancora, con questa pausa tra un tentativo e l'altro
    // (di solito sta ancora stampando, o la rete è caduta per un momento). 0 nei test.
    void impostaPausaRiprova(int ms) { m_pausaRiprova = ms; }

private:
    struct Scambio {
        bool ok = false;
        bool esitoIgnoto = false;   // richiesta forse eseguita, risposta persa
        QString errore;
        RispostaCustom risposta;
    };
    struct UltimoDocumento {
        int numero = 0;
        Money totale;
    };

    Scambio invia(const QByteArray& xml, int attesaMs);
    // Apertura rifiutata perché il documento di prima è rimasto aperto (la K3-F dopo endFiscalReceipt,
    // registro del 24/12/2026): lo chiude con resetPrinter. true = si può rimandare la richiesta.
    bool chiudiRimasto(const Scambio& s);
    Scambio inviaApertura(const QByteArray& xml, int attesaMs);   // invia, e se serve chiudiRimasto e di nuovo
    std::optional<UltimoDocumento> ultimoDocumento();
    EsitoFiscale documento(const QByteArray& xml, std::optional<Money> totaleAtteso);
    EsitoFiscale esitoDaRisposta(const RispostaCustom& r);
    QString verifica(const QByteArray& xml);
    EsitoFiscale simulazione(const Carrello& carrello);
    EsitoFiscale rifiutoInProva(const QString& operazione);
    void annota(const QString& testo);   // riga nel registro degli scambi, se c'è

    std::unique_ptr<TrasportoRt> m_trasporto;
    ConfigurazioneCustom m_conf;
    QString m_matricola;
    QString m_informazioni;
    int m_azzeramento = 0;        // azzeramento in corso (ultima Z + 1), 0 = non noto
    int m_ultimoNumero = -1;      // ultimo documento emesso, -1 = non noto
    bool m_addestramento = false;
    bool m_prova = false;
    int m_pausaRiprova = 3000;
    // Ultima vendita finita con esito incerto: numero dell'ultimo documento prima dell'invio e
    // totale. Serve a riconoscerla quando il cassiere ripete il pagamento (vedi documento()).
    struct Incerto {
        int numeroPrima = 0;
        Money totale;
    };
    std::optional<Incerto> m_incerto;
    // Ultimo documento() finito con un rifiuto: codice d'errore (0 = nessun rifiuto) e numero di prima
    int m_rifiuto = 0;
    int m_numeroPrima = 0;
};

} // namespace mdr
