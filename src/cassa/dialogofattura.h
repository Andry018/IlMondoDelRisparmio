#pragma once

#include "locale/archiviolocale.h"

#include <QDialog>
#include <QJsonObject>
#include <QMap>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace mdr {

class ClientServer;
class Sincronizzatore;

// Fattura di uno scontrino già emesso, dalla cassa: si cerca il cliente (o se ne scrive uno nuovo)
// e il server la numera (emetti_fattura con vendita_id). Righe, importi e pagamento sono quelli
// dello scontrino. Serve il server: senza rete la fattura si fa più tardi, lo scontrino resta valido.
class DialogoFattura : public QDialog {
    Q_OBJECT

public:
    DialogoFattura(ArchivioLocale& archivio, Sincronizzatore& sync, const VenditaLocale& vendita, QWidget* parent = nullptr);

    // Es. "4/2026", vuoto finché il server non l'ha creata
    const QString& numero() const { return m_numero; }

    static QString nomeCliente(const QJsonObject& c);
    // Dati che mancano al cliente per la fattura, vuoto se c'è tutto (come il server)
    static QStringList datiMancanti(const QJsonObject& c);
    // Problema nei dati scritti per un cliente nuovo, vuoto se vanno bene
    static QString controllaNuovo(const QJsonObject& c);

    void cerca();
    void scegli(const QJsonObject& cliente);
    void salvaNuovo();
    void emetti();

private:
    void messaggio(const QString& testo, bool errore = false);
    void occupato(bool si);
    void inviaScontrino();
    void creaFattura();
    void inserisciCliente(const QJsonObject& c);
    QWidget* tastiera();

    ArchivioLocale& m_archivio;
    Sincronizzatore& m_sync;
    ClientServer& m_client;
    VenditaLocale m_vendita;
    const QString m_id;   // della fattura: un secondo invio dopo un timeout non ne crea due
    QString m_numero;
    QJsonObject m_cliente;
    QStackedWidget* m_pagine;
    QLineEdit* m_cerca;
    QListWidget* m_elenco;
    QLabel* m_scelto;
    QLabel* m_messaggio;
    QPushButton* m_emetti;
    QPushButton* m_salva;
    QMap<QString, QLineEdit*> m_campi;
    QLineEdit* m_ultimoCampo = nullptr;
    QTimer* m_ritardo;
    int m_richiesta = 0;   // risposte di ricerche superate: ignorate
};

} // namespace mdr
