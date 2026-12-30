#pragma once

#include "vistaserver.h"

#include <QJsonObject>

class QComboBox;
class QLabel;

namespace mdr {

class TabellaServer;

// Linguetta "Merce ferma" di Vendite (rpc merce_ferma): articoli in giacenza né venduti né arrivati
// da mesi, con i soldi fermi al costo. Doppio clic: scheda dell'articolo.
class MerceFerma : public VistaServer {
    Q_OBJECT

public:
    explicit MerceFerma(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;
    void mostra(const QJsonObject& dati);   // risposta di merce_ferma (anche per i test)

signals:
    void articoloRichiesto(const QString& codice);

private:
    int m_richiesta = 0;
    QComboBox* m_mesi;
    QLabel* m_riepilogo;
    QLabel* m_nota;
    TabellaServer* m_tabella;
};

} // namespace mdr
