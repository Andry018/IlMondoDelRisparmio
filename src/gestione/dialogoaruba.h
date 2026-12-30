#pragma once

#include "locale/clientserver.h"

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;

namespace mdr {

class TabellaServer;

// Nome con cui salvare una fattura da caricare sul sito di Aruba, nella forma dello SDI:
// IT + partita IVA + _ + 5 caratteri, diversi per ogni anno, tipo e numero.
QString nomeFileAruba(const QString& partitaIva, bool notaCredito, int anno, int numero);

// "Collega le fatture…" (scheda Fatture, solo amministratore): con quale servizio partono.
//   Aruba da solo (account Premium o con delega): nome utente e password vanno sul server
//   Aruba a mano (account base): il file si salva e si carica sul sito
//   Openapi: si passa a DialogoOpenapi (exec() restituisce ApriOpenapi)
class DialogoServizioFatture : public QDialog {
    Q_OBJECT

public:
    static constexpr int ApriOpenapi = 2;

    // stato: risposta di stato_sdi()
    DialogoServizioFatture(ClientServer& client, const QJsonObject& stato, QWidget* parent = nullptr);

private:
    void scelta();
    void salva();
    void scollega();
    void chiama(const QString& funzione, const QJsonObject& parametri, const QString& fatto);

    ClientServer& m_client;
    QJsonObject m_stato;
    QRadioButton* m_automatico;
    QRadioButton* m_aMano;
    QRadioButton* m_openapi;
    QWidget* m_accesso;
    QComboBox* m_ambiente;
    QLineEdit* m_utente;
    QLineEdit* m_password;
    QPushButton* m_ok;
    QPushButton* m_scollega;
};

// Fatture dentro un file scaricato: .xml, .p7m oppure uno .zip che ne contiene. Vuota se non ce ne sono.
struct FileFattura {
    QString nome;
    QString xml;
};
QList<FileFattura> fattureNelFile(const QString& percorso);

// Fatture trovate in quei file, chieste al server senza registrare niente.
struct FattureTrovate {
    QJsonArray nuove;        // fornitore, partita_iva, tipo_documento, numero, data, totale, xml, nome_file, impronta
    QStringList problemi;    // errori del server
    int presenti = 0;        // già registrate
    int saltate = 0;         // file che non sono fatture ricevute dal negozio
};
void controllaFattureFornitori(ClientServer& client, const QStringList& file, QWidget* parent,
                               std::function<void(const FattureTrovate&)> fatto);

// Fatture dei fornitori con l'account base: si scaricano dal sito di Aruba col browser e, finché questa
// finestra è aperta, quelle che arrivano nella cartella Download compaiono nell'elenco. Niente entra
// da solo: ognuna si guarda e poi si importa o si scarta.
class DialogoFornitoriAruba : public QDialog {
    Q_OBJECT

public:
    // cartella: vuota = Download dell'utente. impostazioni: file .ini dove ricordare le scartate
    DialogoFornitoriAruba(ClientServer& client, const QString& cartella, const QString& impostazioni, QWidget* parent = nullptr);

    QString daControllare;   // dopo accept(): fattura importata da aprire subito in Magazzino

private:
    void controlla();
    void leggi(const QStringList& file);
    void mostraElenco(const QString& premessa = {});
    void vedi();
    void importa();
    void scarta();
    void togli(const QString& impronta);

    ClientServer& m_client;
    QString m_cartella;
    QString m_impostazioni;
    QSet<QString> m_fatti;       // file già guardati (percorso, dimensione, ora)
    QSet<QString> m_visti;       // al giro prima: si aspetta che lo scaricamento sia finito
    QStringList m_scartate;      // impronte, su questo computer
    QJsonArray m_nuove;
    bool m_occupato = false;
    QLabel* m_stato;
    QCheckBox* m_ancheScartate;
    TabellaServer* m_elenco;
    QPushButton* m_vedi;
    QPushButton* m_importa;
    QPushButton* m_scarta;
};

} // namespace mdr
