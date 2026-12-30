#pragma once

#include "locale/clientserver.h"
#include "openapi.h"

#include <QDialog>
#include <QJsonObject>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QStackedWidget;

namespace mdr {

// "Collega Openapi" (scheda Fatture, solo amministratore): con email e APIKey dell'account
// crea il token per le fatture e controlla l'azienda, oppure prova un token incollato; poi lo
// salva sul server (salva_configurazione_sdi). Niente terminale, niente file da modificare.
class DialogoOpenapi : public QDialog {
    Q_OBJECT

public:
    // stato: risposta di stato_sdi(), per sapere se è già collegato.
    DialogoOpenapi(ClientServer& client, const QJsonObject& stato, QWidget* parent = nullptr);

    // Per i test: indirizzi di Openapi al posto di quelli veri.
    static void impostaIndirizzi(std::function<IndirizziOpenapi(bool produzione)> f);

private:
    void collega();
    void scollega();
    void occupato(bool si);
    void salva(const EsitoOpenapi& esito, bool produzione);
    void fine(const EsitoOpenapi& esito);   // messaggio finale e chiusura
    QString m_chiave;   // APIKey da salvare sul server dopo il token (per i consumi)

    ClientServer& m_client;
    QJsonObject m_negozio;   // impostazioni del negozio (partita IVA, ragione sociale, email)
    QComboBox* m_ambiente;
    QRadioButton* m_conAccount;
    QStackedWidget* m_pagine;
    QLineEdit* m_email;
    QLineEdit* m_apiKey;
    QCheckBox* m_passive;
    QLineEdit* m_token;
    QLabel* m_avanzamento;
    QPushButton* m_collega;
    QPushButton* m_scollega;
};

} // namespace mdr
