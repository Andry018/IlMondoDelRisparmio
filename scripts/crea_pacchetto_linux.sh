#!/bin/bash
# Crea il pacchetto della cassa per Linux: dist/MondoDelRisparmio-<versione>-linux-amd64.tar.gz
# Va lanciato su Debian 13 (anche in WSL): il programma usa le librerie Qt di quel sistema.
# Uso: bash scripts/crea_pacchetto_linux.sh [cartella di uscita]
set -eu
radice=$(dirname "$(dirname "$(readlink -f "$0")")")
uscita=${1:-$radice/dist}
versione=$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' "$radice/CMakeLists.txt" | head -1)
nome="MondoDelRisparmio-$versione-linux-amd64"
cd "$radice"
cmake --preset linux-release -DMDR_BUILD_TESTS=OFF > /dev/null
cmake --build --preset linux-release -j "${MDR_PROCESSI:-4}" --target mdr-cassa mdr-prova-rt

lavoro=$(mktemp -d); trap 'rm -rf "$lavoro"' EXIT
app="$lavoro/$nome/app"
mkdir -p "$app"
install -m 755 -s build/release/bin/mdr-cassa build/release/bin/mdr-prova-rt "$app"
# a capo LF anche se i sorgenti vengono da Windows: con CRLF bash non li legge
for f in aggiorna.sh avvia-cassa.sh; do tr -d '\r' < "installazione/linux/$f" > "$app/$f"; chmod 755 "$app/$f"; done
for f in installa.sh LEGGIMI.txt; do tr -d '\r' < "installazione/linux/$f" > "$lavoro/$nome/$f"; done
cp src/cassa/risorse/icona.png "$app/icona.png"
cp src/cassa/risorse/euro/CREDITI.txt "$app/CREDITI-immagini.txt"
echo "$versione" > "$app/versione.txt"

# Pacchetti Debian delle librerie usate davvero, piu' quelle che Qt carica da solo e i caratteri
{
    for f in "$app/mdr-cassa" "$app/mdr-prova-rt"; do ldd "$f"; done | awk '/=> \//{print $3}' | sort -u |
        while read -r lib; do dpkg -S "$(readlink -f "$lib")" 2> /dev/null || dpkg -S "$lib" 2> /dev/null || true; done |
        sed 's/:.*//' | grep -E '^(libqt6|libssl)'
    printf '%s\n' libqt6sql6-sqlite qt6-qpa-plugins libxcb-cursor0 ca-certificates fonts-dejavu fonts-noto-core x11-xserver-utils
} | sort -u > "$lavoro/$nome/librerie.txt"

mkdir -p "$uscita"
tar -C "$lavoro" --owner=0 --group=0 -czf "$uscita/$nome.tar.gz" "$nome"
echo "Pacchetto pronto: $uscita/$nome.tar.gz ($(du -h "$uscita/$nome.tar.gz" | cut -f1))"
