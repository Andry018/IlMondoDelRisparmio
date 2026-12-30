#pragma once

#include "vistaserver.h"

#include <QJsonObject>

class QLabel;

namespace mdr {

class GraficoBarre;

// Linguetta "Vendite" della scheda articolo (rpc andamento_articolo): pezzi degli ultimi 12 mesi,
// venduto e guadagno per anno, ultimi arrivi.
class AndamentoArticolo : public VistaServer {
    Q_OBJECT

public:
    explicit AndamentoArticolo(ClientServer& client, QWidget* parent = nullptr);
    void impostaArticolo(const QString& id);   // vuoto = nessuno; legge solo quando è visibile
    void aggiorna() override;
    void mostra(const QJsonObject& dati);      // risposta di andamento_articolo (anche per i test)

protected:
    void showEvent(QShowEvent* e) override;

private:
    QString m_id;
    QString m_letto;
    int m_richiesta = 0;
    QLabel* m_titolo;
    GraficoBarre* m_grafico;
    QLabel* m_anni;
    QLabel* m_arrivi;
};

} // namespace mdr
