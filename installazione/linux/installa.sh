#!/bin/bash
# Installa la cassa su Debian 13 a 64 bit con Xfce:
#   sudo bash installa.sh               programma, accesso senza password e apertura all'accensione
#   sudo bash installa.sh --solo-programma     senza toccare accesso e avvio
# Si puo' rilanciare: sostituisce il programma, vendite e impostazioni restano.
set -eu
qui=$(dirname "$(readlink -f "$0")")
errore() { echo; echo "ERRORE: $*" >&2; exit 1; }

[ "$(id -u)" = 0 ] || errore "serve il permesso di amministratore: sudo bash installa.sh"
utente=${MDR_UTENTE:-${SUDO_USER:-}}
[ -n "$utente" ] && [ "$utente" != root ] || errore "lanciarlo dall'utente della cassa con: sudo bash installa.sh"
id "$utente" > /dev/null 2>&1 || errore "utente $utente non trovato"
[ "$(dpkg --print-architecture)" = amd64 ] || errore "serve un sistema a 64 bit (amd64)"
[ -x "$qui/app/mdr-cassa" ] || errore "pacchetto incompleto: manca app/mdr-cassa"
casa=$(getent passwd "$utente" | cut -d: -f6)
base="$casa/MondoDelRisparmio"
app="$base/app"
if pgrep -u "$utente" -f "^$app/mdr-cassa" > /dev/null; then errore "la cassa e' aperta: chiuderla e riprovare"; fi

echo "1. Librerie"
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
# shellcheck disable=SC2046
apt-get install -y -q --no-install-recommends $(cat "$qui/librerie.txt")

echo "2. Programma in $app"
install -d -o "$utente" -g "$(id -gn "$utente")" "$base"
rm -rf "$app.nuova"
cp -r "$qui/app" "$app.nuova"
rm -rf "$app.precedente"
[ -d "$app" ] && mv "$app" "$app.precedente"
mv "$app.nuova" "$app"
chown -R "$utente:" "$base"
if ldd "$app/mdr-cassa" | grep "not found"; then errore "mancano delle librerie: questo sistema non e' adatto al pacchetto"; fi

voce() {   # file, comando, altre righe
    # Da utente: anche le cartelle in mezzo (.config, .local) devono restare sue, se no non puo' scriverci
    runuser -u "$utente" -- mkdir -p "$(dirname "$1")"
    printf '[Desktop Entry]\nType=Application\nName=Cassa Mondo del Risparmio\nExec="%s"\nIcon=%s\nTerminal=false\n%s' \
        "$2" "$app/icona.png" "${3:-}" > "$1"
    chown "$utente:" "$1"
}
voce "$casa/.local/share/applications/mdr-cassa.desktop" "$app/avvia-cassa.sh" $'Categories=Office;\n'

if [ "${1:-}" != "--solo-programma" ]; then
    echo "3. Accesso senza password e cassa aperta all'accensione"
    voce "$casa/.config/autostart/mdr-cassa.desktop" "$app/avvia-cassa.sh"
    # Salvaschermo e risparmio energia spegnerebbero lo schermo o chiederebbero la password
    for nome in xfce4-screensaver light-locker xfce4-power-manager; do
        if [ -f "/etc/xdg/autostart/$nome.desktop" ]; then
            printf '[Desktop Entry]\nType=Application\nName=%s\nHidden=true\n' "$nome" > "$casa/.config/autostart/$nome.desktop"
            chown "$utente:" "$casa/.config/autostart/$nome.desktop"
        fi
    done
    systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target > /dev/null 2>&1 || true
    if [ -d /etc/lightdm ]; then
        install -d /etc/lightdm/lightdm.conf.d
        printf '[Seat:*]\nautologin-user=%s\nautologin-user-timeout=0\n' "$utente" > /etc/lightdm/lightdm.conf.d/50-mdr-cassa.conf
    else
        echo "   ATTENZIONE: manca lightdm (la schermata di accesso di Xfce): l'accesso senza password va impostato a mano"
    fi
fi

echo
echo "Fatto: versione $(cat "$app/versione.txt"). Riavviando il PC la cassa si apre da sola."
