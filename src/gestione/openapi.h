#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace mdr {

// Indirizzi di Openapi: servizio dei token (OAuth) e fatture (Invoice), di prova o veri.
struct IndirizziOpenapi {
    QUrl oauth;
    QUrl fatture;
};
IndirizziOpenapi indirizziOpenapi(bool produzione);

// Permessi del token che il connettore usa per le fatture (e solo quelli), per il dominio
// del servizio fatture: "POST:invoice.openapi.com/IT-invoices", ...
QStringList scopeFatture(const QUrl& fatture);
// Permessi del token temporaneo con cui si controlla e completa l'azienda su Openapi.
QStringList scopeConfigurazione(const QUrl& fatture);

// Dati del negozio per la configurazione dell'azienda su Openapi (POST /IT-configurations).
struct AziendaOpenapi {
    QString partitaIva;
    QString ragioneSociale;
    QString email;          // non si cambia più dopo la creazione
    bool passive = true;    // ricevere anche le fatture dei fornitori (serve PIC7CPS sull'Agenzia)
};

struct EsitoOpenapi {
    bool ok = false;
    QString errore;            // se non ok: cosa dire all'utente
    QString token;             // token per le fatture
    QDateTime scadenza;        // del token (non nota per un token incollato)
    qint64 creditoCentesimi = -1;   // credito del wallet, -1 se non letto
    QStringList avvisi;        // cose da sistemare che non impediscono il collegamento
};

// Consumi del mese letti dal connettore (consumi_sdi): credito e richieste per scope di Openapi.
struct RiepilogoConsumi {
    qint64 creditoCentesimi = -1;   // -1 se non letto
    int invii = 0;                  // fatture inviate (POST .../IT-invoices)
    int inviiCompresi = -1;         // compresi nel piano o gratuiti; -1 se senza limite o non indicato
    int richieste = 0;              // tutte le richieste del mese
    int pagate = 0;                 // richieste a pagamento del mese
};
RiepilogoConsumi riepilogoConsumi(const QJsonObject& consumi);

// Collega l'account Openapi del negozio senza passare dalla console: con email e APIKey
// crea il token per le fatture, controlla (e se serve crea) l'azienda, prova il token.
// L'APIKey la salva poi la gestione sul server (salva_chiave_openapi), per leggere i consumi.
class CollegamentoOpenapi : public QObject {
    Q_OBJECT

public:
    CollegamentoOpenapi(const IndirizziOpenapi& indirizzi, QObject* parent = nullptr);

    using Fatto = std::function<void(const EsitoOpenapi&)>;
    void accedi(const QString& email, const QString& apiKey, const AziendaOpenapi& azienda, Fatto fatto);
    // Token creato dalla console e incollato: si prova soltanto.
    void provaToken(const QString& token, const QString& partitaIva, Fatto fatto);

    // Messaggio leggibile da una risposta di errore di Openapi.
    static QString messaggioErrore(int stato, const QByteArray& corpo);

signals:
    void passo(const QString& descrizione);

private:
    struct Risposta {
        int stato = 0;   // 0 = rete
        QJsonObject json;
        QByteArray corpo;
        QString errore;
        bool ok() const { return stato >= 200 && stato < 300; }
    };
    void invia(const QByteArray& metodo, const QUrl& url, const QByteArray& autorizzazione, const QJsonObject* corpo,
               std::function<void(const Risposta&)> poi);
    QByteArray basic() const;
    void creaToken(const QString& nome, const QStringList& scope, int durataSecondi,
                   std::function<void(const Risposta&)> poi);
    void configuraAzienda(const QString& tokenTemporaneo, std::function<void(const QString& avviso)> poi);
    void prova(const QString& token, const QString& partitaIva, std::function<void(const QString& errore, const QString& avviso)> poi);

    QNetworkAccessManager* m_rete;
    IndirizziOpenapi m_indirizzi;
    QString m_email;
    QString m_apiKey;
    AziendaOpenapi m_azienda;
};

} // namespace mdr
