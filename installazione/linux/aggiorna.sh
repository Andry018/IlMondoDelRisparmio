#!/bin/bash
# Installa su Linux un aggiornamento gia' scaricato e verificato (firma controllata dal programma).
# Come installazione/aggiorna.ps1 su Windows, senza la parte del server (che resta su Windows).
# Lo lancia mdr-cassa, da una copia in /tmp, subito prima di chiudersi:
#   1. aspetta che la cassa sia chiusa   2. apre il pacchetto in <cartella>.nuova
#   3. mette la nuova versione al posto di quella attuale, che resta in <cartella>.precedente
#   4. riavvia e aspetta la conferma (<dati>/avvio_ok)   5. se non arriva, rimette quella di prima
# Vendite e impostazioni stanno in <dati> e non vengono toccate.
#
# Uso: aggiorna.sh <pacchetto> <cartella programma> <dati> <versione> <pid> <programma> [argomenti...]
set -u
pacchetto=$1; cartella=${2%/}; dati=$3; versione=$4; pid=$5; programma=$6
shift 6
argomenti=("$@")
attesa=${MDR_ATTESA_AVVIO:-90}
nuova="$cartella.nuova"
precedente="$cartella.precedente"
conferma="$dati/avvio_ok"
cd /
mkdir -p "$dati/aggiornamenti"

scrivi() { echo "$(date '+%F %T')  $*" >> "$dati/aggiornamento.log"; }
# La cassa lo legge quando riparte, lo mostra e lo cancella: "OK|testo" o "ERRORE|testo"
esito() { printf '%s|%s' "$1" "$2" > "$dati/aggiornamenti/esito.txt"; }
stacca=$(command -v setsid || true)   # la cassa non deve chiudersi insieme a questo script
avvia() { $stacca "$cartella/$programma" ${argomenti[@]+"${argomenti[@]}"} "$@" > /dev/null 2>&1 < /dev/null & processo=$!; }
# --dopo-aggiornamento: senza, ritroverebbe il pacchetto pronto e ricomincerebbe da capo
riapri_com_era() { esito ERRORE "$1"; avvia --dopo-aggiornamento; exit 1; }

scrivi "Aggiornamento $versione da $pacchetto"

# 1. La cassa si e' chiusa da sola dopo aver lanciato questo script
for ((i = 0; i < 120; i++)); do kill -0 "$pid" 2> /dev/null || break; sleep 0.5; done
if kill -0 "$pid" 2> /dev/null; then
    scrivi "ERRORE: il programma non si e' chiuso, aggiornamento rimandato"
    exit 1
fi

# 2. Pacchetto
rm -rf "$nuova"; mkdir -p "$nuova"
if ! tar -xzf "$pacchetto" -C "$nuova" --strip-components=1 2>> "$dati/aggiornamento.log" || [ ! -x "$nuova/app/$programma" ]; then
    scrivi "ERRORE: pacchetto non valido. Resta la versione attuale."
    rm -rf "$nuova"
    riapri_com_era "Il pacchetto della versione $versione non si apre. Resta la versione di prima."
fi

# 3. Scambio delle cartelle
rm -rf "$precedente"
if ! mv "$cartella" "$precedente"; then
    rm -rf "$nuova"
    riapri_com_era "Non si è riusciti a sostituire il programma. Resta la versione di prima."
fi
if ! mv "$nuova/app" "$cartella"; then
    scrivi "ERRORE nello scambio delle cartelle. Ripristino."
    rm -rf "$cartella" "$nuova"; mv "$precedente" "$cartella"
    riapri_com_era "Non si è riusciti a sostituire il programma. Resta la versione di prima."
fi
rm -rf "$nuova"

# 4. La nuova versione deve confermare di essere partita
rm -f "$conferma"
avvia --conferma-avvio
for ((i = 0; i < attesa * 2; i++)); do
    sleep 0.5
    if [ -e "$conferma" ]; then
        rm -f "$conferma"
        scrivi "Aggiornamento $versione installato. Versione precedente in $precedente"
        esito OK "Aggiornamento $versione completato."
        exit 0
    fi
    kill -0 "$processo" 2> /dev/null || break
done

# 5. Non parte: si torna indietro
scrivi "ERRORE: la versione $versione non si e' avviata. Ripristino della versione precedente."
kill -9 "$processo" 2> /dev/null; sleep 0.5
rm -rf "$cartella"
if ! mv "$precedente" "$cartella"; then
    scrivi "ERRORE GRAVE nel ripristino. Reinstallare con installa.sh"
    exit 1
fi
printf '%s' "$versione" > "$dati/aggiornamenti/fallita.txt"
scrivi "Versione precedente ripristinata"
riapri_com_era "La versione $versione non si è aperta: è tornata quella di prima."
