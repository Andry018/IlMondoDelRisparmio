#pragma once

#include "vistaserver.h"

#include <QJsonObject>

class QComboBox;
class QLabel;

namespace mdr {

class GraficoBarre;
class TabellaServer;

// Linguetta "Guadagno" di Vendite (rpc guadagno): venduto senza IVA meno il costo, nel periodo scelto,
// per articolo, reparto o mese. Doppio clic su un articolo: la sua scheda.
class GuadagnoVendite : public VistaServer {
    Q_OBJECT

public:
    explicit GuadagnoVendite(ClientServer& client, QWidget* parent = nullptr);
    void impostaPeriodo(const QDate& dal, const QDate& al) { m_dal = dal; m_al = al; }
    void aggiorna() override;
    void mostra(const QJsonObject& dati);   // risposta di guadagno (anche per i test)

signals:
    void articoloRichiesto(const QString& codice);

private:
    enum Vista { Migliori, Scarsi, Reparti, Mesi };
    void mostraVista();

    int m_richiesta = 0;
    QDate m_dal, m_al;
    QJsonObject m_dati;
    QComboBox* m_vista;
    QLabel* m_riepilogo;
    QLabel* m_nota;
    GraficoBarre* m_grafico;
    TabellaServer* m_articoli;
    TabellaServer* m_gruppi;   // reparti o mesi
};

} // namespace mdr
