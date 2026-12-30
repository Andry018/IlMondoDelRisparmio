#pragma once

#include "vistaserver.h"

#include <QJsonObject>

class QLabel;

namespace mdr {

class TabellaServer;

// Magazzino: articoli sotto scorta, ultimi carichi, carico merce da fornitore e inventario.
class VistaMagazzino : public VistaServer {
    Q_OBJECT

public:
    explicit VistaMagazzino(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;

    void apriCarico();
    // Carico da una fattura passiva arrivata dallo SDI: intestazione precompilata e, a carico
    // registrato, fattura collegata (fatture_passive.documento_id).
    void apriCaricoDaFattura();
    void controllaFattura(const QString& passivaId);   // appena importata: si apre subito
    // Carico proposto dal palmare (v_carichi_da_approvare): controllo, poi approva o rifiuta.
    void apriApprovazione(const QJsonObject& carico);
    void apriInventario();
    void apriGiacenze();   // quelle sotto zero, da ricontare
    // Dopo ogni carico (o riaprendone uno): costi prima e dopo, prezzi e guadagno di tutti gli articoli
    void apriVariazioni(const QString& documentoId);
    void impostaCambiaPrezzi(bool si) { m_cambiaPrezzi = si; }   // il magazziniere vede soltanto

signals:
    void cambiato();   // carico registrato, approvato o rifiutato: l'avviso va ricontato

private:
    void apriFattura(const QJsonObject& fattura);

    bool m_cambiaPrezzi = false;
    QWidget* m_avvisoGiacenze = nullptr;   // nascosto se non ce ne sono sotto zero
    QLabel* m_testoGiacenze = nullptr;
    TabellaServer* m_daApprovare = nullptr;
    TabellaServer* m_sottoscorta = nullptr;
    TabellaServer* m_carichi = nullptr;
    TabellaServer* m_passive = nullptr;
};

} // namespace mdr
