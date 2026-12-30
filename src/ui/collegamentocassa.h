#pragma once

#include <QDialog>
#include <QJsonArray>
#include <QObject>
#include <QStringList>
#include <QUrl>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace mdr {

class ClientServer;

// Collega questo PC al server come una delle casse del negozio (CASSA1, CASSA2...): un
// amministratore scrive nome e PIN, il server prepara il collegamento (collega_cassa) e il
// programma lo usa subito. Da lì in poi il PC resta collegato da solo: niente password da
// scrivere o da conservare. La sessione dell'amministratore non si salva.
// Usata dalla prima installazione e da Impostazioni > "Collega la cassa...".
class CollegamentoCassa : public QObject {
    Q_OBJECT

public:
    explicit CollegamentoCassa(QObject* parent = nullptr);

    void configura(const QUrl& server, const QString& apiKey);   // un altro server: si ricomincia
    void entra(const QString& nome, const QString& pin);         // → entrato() o errore()
    bool pronto() const { return m_entrato; }                    // amministratore riconosciuto
    bool inCorso() const { return m_inCorso; }

    // Le casse che ci sono già e, di quelle, le collegate a un PC (dopo entrato()).
    QStringList casse() const;
    bool giaCollegata(const QString& codice) const;
    // Codice da proporre: la prima cassa senza PC, altrimenti il primo CASSAn libero.
    QString proposta() const;

    // → collegata(), oppure daSostituire() se è già collegata e sostituisci è false, o errore()
    void collega(const QString& codice, bool sostituisci);

    static QString prossimaCassa(const QStringList& esistenti);
    static bool codiceValido(const QString& codice);

signals:
    void entrato();
    void collegata(const QString& codice, const QString& account, const QString& refreshToken);
    void daSostituire(const QString& codice);
    void errore(const QString& testo);

private:
    void fallito(const QString& testo);

    ClientServer* m_amministratore;
    ClientServer* m_cassa;
    QUrl m_server;
    QString m_apiKey;
    QJsonArray m_elenco;
    QString m_codice;
    bool m_entrato = false;
    bool m_inCorso = false;
};

// Impostazioni della cassa: nome e PIN di un amministratore e quale cassa è questo PC.
class DialogoCollegaCassa : public QDialog {
    Q_OBJECT

public:
    DialogoCollegaCassa(const QUrl& server, const QString& apiKey, const QString& terminale, QWidget* parent = nullptr);

    // Il PC può essere solo la cassa di adesso (operazioni in coda): il codice non si cambia
    void bloccaCodice(const QString& perche);

    QString codice() const { return m_esitoCodice; }
    QString account() const { return m_account; }
    QString refreshToken() const { return m_refreshToken; }

private:
    void avvia();
    void mostra(const QString& testo, bool errore);

    CollegamentoCassa* m_collegamento;
    QLineEdit* m_nome;
    QLineEdit* m_pin;
    QLineEdit* m_cassa;
    QCheckBox* m_sostituisci;
    QLabel* m_stato;
    QPushButton* m_collega;
    QString m_esitoCodice;
    QString m_account;
    QString m_refreshToken;
};

} // namespace mdr
