#pragma once

#include <QDialog>
#include <QJsonArray>

class QCheckBox;
class QLabel;
class QPushButton;
class QTableWidget;

namespace mdr {

class ClientServer;

// Riepilogo dopo un carico (variazioni_carico sul server): per ogni articolo costo prima e dopo,
// prezzo, guadagno e prezzo proposto. Si spuntano le righe e si applicano i prezzi, oppure si
// conferma quello attuale; chi non può cambiare i prezzi (magazziniere) vede soltanto.
class DialogoVariazioni : public QDialog {
    Q_OBJECT

public:
    DialogoVariazioni(ClientServer& client, const QString& documentoId, bool cambiaPrezzi, QWidget* parent = nullptr);

    void carica();

signals:
    void prezziCambiati();

private:
    enum Colonna { Scelta, Articolo, Situazione, CostoPrima, CostoOra, Variazione, Prezzo, Guadagno, Nuovo, NumeroColonne };

    void mostra(const QJsonArray& righe);
    void ricalcolaRiga(int riga);
    void aggiornaStato();
    void filtra();
    void applica(bool lasciaAttuali);

    ClientServer& m_client;
    QString m_documentoId;
    bool m_cambiaPrezzi;
    QJsonArray m_righe;
    QLabel* m_riepilogo;
    QTableWidget* m_tabella;
    QCheckBox* m_soloCambiati;
    QLabel* m_stato;
    QPushButton* m_applica;
    QPushButton* m_lascia;
};

} // namespace mdr
