#pragma once

class QWidget;

namespace mdr {

// Come si apre la cassa. Automatico: sullo schermo touch a schermo intero (bloccata, non si esce per
// sbaglio col dito), su uno schermo normale in una finestra grande, con la barra del computer e la X.
// Gli altri due sono la scelta fatta a mano in Impostazioni: certi schermi touch vecchi per Windows
// sono un mouse e non si riconoscono.
enum class ModoSchermo { Automatico, Intero, Finestra };

bool schermoTouch();   // questo PC ha uno schermo che si tocca?

bool aSchermoIntero(ModoSchermo modo, bool touch);

// Dopo il tasto "Metti in finestra / a schermo intero": se è quello che farebbe da sola, resta Automatico.
ModoSchermo sceltaSchermo(bool intero, bool touch);

void mostraFinestra(QWidget* finestra, bool intero);

} // namespace mdr
