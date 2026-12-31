#!/bin/bash
# Avvio della cassa all'accensione del PC: schermo sempre acceso, poi il programma a schermo intero.
if command -v xset > /dev/null && [ -n "${DISPLAY:-}" ]; then
    xset s off; xset s noblank; xset -dpms
fi
# Le barre di Xfce si nascondono (tornano toccando il bordo dello schermo): se no, quando la cassa
# mostra un avviso, coprono le linguette in alto e i tasti in basso.
if command -v xfconf-query > /dev/null; then
    for ((i = 0; i < 20; i++)); do   # all'accensione le barre possono non essere ancora pronte
        barre=$(xfconf-query -c xfce4-panel -p /panels 2> /dev/null | grep -E '^[0-9]+$')
        [ -n "$barre" ] && break; sleep 0.25
    done
    for barra in $barre; do
        xfconf-query -c xfce4-panel -p "/panels/panel-$barra/autohide-behavior" -n -t uint -s 2 || true
    done
fi
exec "$(dirname "$(readlink -f "$0")")/mdr-cassa" --schermo-intero "$@"
