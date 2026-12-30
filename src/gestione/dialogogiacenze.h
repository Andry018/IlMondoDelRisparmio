#pragma once

#include "locale/clientserver.h"

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>

class QLabel;
class QLineEdit;
class QPushButton;

namespace mdr {

class TabellaServer;

// Magazzino > Giacenze sotto zero (rpc giacenze_da_controllare): si conta sullo scaffale, si scrive il
// numero, Invio e si passa al prossimo. Ogni conta è una rettifica_inventario. Col lettore si sceglie un
// articolo qualsiasi, anche fuori dall'elenco.
class DialogoGiacenze : public QDialog {
    Q_OBJECT

public:
    explicit DialogoGiacenze(ClientServer& client, QWidget* parent = nullptr);
    void carica();
    void mostra(const QJsonObject& dati);   // risposta di giacenze_da_controllare (anche per i test)

private:
    void scegli(const QJsonObject& articolo);   // vuoto = nessuno
    void prossimo(int riga);
    void cercaCodice(const QString& codice);
    void registra();
    void mostraConteggio();

    ClientServer& m_client;
    QJsonObject m_corrente;
    QJsonObject m_ultima;      // l'ultima registrata, per rifarla se era sbagliata
    int m_articoli = 0;        // sotto zero in tutto, anche oltre le righe mostrate
    bool m_inCorso = false;
    QLabel* m_conteggio;
    QLineEdit* m_codice;
    TabellaServer* m_tabella;
    QLabel* m_articolo;
    QLineEdit* m_contati;
    QPushButton* m_registra;
    QPushButton* m_rifai;
    QLabel* m_esito;
};

} // namespace mdr
