#!/bin/bash
# Prova di installazione/linux/aggiorna.sh con programmi finti: aggiornamento riuscito, versione che non
# parte (torna quella di prima), pacchetto rovinato. Niente rete, niente permessi: tutto in una cartella temporanea.
set -u
script=$(dirname "$(readlink -f "$0")")/../installazione/linux/aggiorna.sh
base=$(mktemp -d); trap 'rm -rf "$base"' EXIT
export MDR_ATTESA_AVVIO=4
errori=0
controlla() { if eval "$2"; then echo "ok      $1"; else echo "ERRORE  $1"; errori=$((errori + 1)); fi; }

# Cassa finta: scrive versione e argomenti; con "buona" conferma l'avvio
finta() {   # cartella, versione, buona|rotta
    mkdir -p "$1"
    cat > "$1/mdr-cassa" <<FINE
#!/bin/bash
printf '%s' "$2" > "\$MDR_DATI/partita.txt"; printf '[%s]' "\$@" > "\$MDR_DATI/argomenti.txt"
[ "$3" = rotta ] && exit 1
case " \$* " in *" --conferma-avvio "*) sleep 0.3; echo $2 > "\$MDR_DATI/avvio_ok";; esac
FINE
    chmod 755 "$1/mdr-cassa"; echo "$2" > "$1/versione.txt"
}
prepara() {   # nome, buona|rotta
    casa="$base/$1 con spazi"; dati="$casa/dati"; export MDR_DATI="$dati"
    mkdir -p "$dati"; finta "$casa/app" 1.0.0 buona; echo vendite > "$dati/cassa.sqlite"
    finta "$casa/pacco/Mondo/app" 2.0.0 "$2"
    tar -C "$casa/pacco" -czf "$casa/p.tar.gz" Mondo
    sleep 1 & vecchia=$!
}
aggiorna() { bash "$script" "$casa/p.tar.gz" "$casa/app" "$dati" 2.0.0 "$vecchia" mdr-cassa --schermo-intero "--dati" "$dati"; esce=$?; sleep 0.7; }

prepara riuscito buona; aggiorna
controlla "riuscito: codice 0" '[ $esce = 0 ]'
controlla "riuscito: c'e' la versione nuova" '[ "$(cat "$casa/app/versione.txt")" = 2.0.0 ]'
controlla "riuscito: quella di prima e' da parte" '[ "$(cat "$casa/app.precedente/versione.txt")" = 1.0.0 ]'
controlla "riuscito: esito per la cassa" 'grep -q "^OK|" "$dati/aggiornamenti/esito.txt"'
controlla "riuscito: argomenti conservati, spazi compresi" 'grep -qF "[--schermo-intero][--dati][$dati][--conferma-avvio]" "$dati/argomenti.txt"'
controlla "riuscito: vendite intatte" '[ "$(cat "$dati/cassa.sqlite")" = vendite ]'
controlla "riuscito: niente avanzi" '[ ! -e "$casa/app.nuova" ] && [ ! -e "$dati/avvio_ok" ]'

prepara rotta rotta; aggiorna
controlla "non parte: torna quella di prima" '[ "$(cat "$casa/app/versione.txt")" = 1.0.0 ] && [ "$(cat "$dati/partita.txt")" = 1.0.0 ]'
controlla "non parte: segnata come fallita" '[ "$(cat "$dati/aggiornamenti/fallita.txt")" = 2.0.0 ]'
controlla "non parte: non riprova subito" 'grep -qF "[--dopo-aggiornamento]" "$dati/argomenti.txt"'
controlla "non parte: lo dice" 'grep -q "^ERRORE|" "$dati/aggiornamenti/esito.txt"'

prepara rovinato buona; echo spazzatura > "$casa/p.tar.gz"; aggiorna
controlla "rovinato: resta quella di prima, riaperta" '[ "$(cat "$casa/app/versione.txt")" = 1.0.0 ] && [ "$(cat "$dati/partita.txt")" = 1.0.0 ]'

echo; [ $errori = 0 ] && echo "Tutto superato" || echo "$errori errori"
exit $((errori > 0))
