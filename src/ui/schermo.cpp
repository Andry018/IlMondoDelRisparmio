#include "schermo.h"

#include <QInputDevice>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace mdr {

bool schermoTouch()
{
#ifdef Q_OS_WIN
    // Detto da Windows: digitalizzatore pronto e a tocco (non la penna di una tavoletta)
    const int d = GetSystemMetrics(SM_DIGITIZER);
    if ((d & NID_READY) && (d & (NID_INTEGRATED_TOUCH | NID_EXTERNAL_TOUCH)))
        return true;
#endif
    for (const auto* dispositivo : QInputDevice::devices())
        if (dispositivo->type() == QInputDevice::DeviceType::TouchScreen)
            return true;
    return false;
}

bool aSchermoIntero(ModoSchermo modo, bool touch)
{
    return modo == ModoSchermo::Automatico ? touch : modo == ModoSchermo::Intero;
}

ModoSchermo sceltaSchermo(bool intero, bool touch)
{
    if (intero == touch)
        return ModoSchermo::Automatico;
    return intero ? ModoSchermo::Intero : ModoSchermo::Finestra;
}

void mostraFinestra(QWidget* finestra, bool intero)
{
    if (intero)
        finestra->showFullScreen();
    else
        finestra->showMaximized();
}

} // namespace mdr
