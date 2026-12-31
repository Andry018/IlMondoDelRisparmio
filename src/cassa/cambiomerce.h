#pragma once

#include "core/carrello.h"

#include <QMetaType>
#include <QUuid>

namespace mdr {

// Cambio merce: cosa torna indietro (da VistaVendite) mentre alla cassa si passano i prodotti
// nuovi. Finché non si paga non si stampa niente; al pagamento escono prima il documento di reso e
// poi lo scontrino nuovo, e il cliente paga (o riceve) solo la differenza.
struct CambioMerce {
    QUuid vendita;         // scontrino da cui viene la merce resa
    QString documento;     // il suo numero, es. 0042-0008
    Carrello reso;         // righe rese, rimborso in contanti
    bool emesso = false;   // documento di reso già uscito
};

} // namespace mdr

Q_DECLARE_METATYPE(mdr::CambioMerce)
