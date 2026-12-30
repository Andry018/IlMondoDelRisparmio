# Trasloco del server, passo 1 (sul PC VECCHIO): esporta tutto quello che serve per rifare il
# server su un altro PC con gli stessi dati e la STESSA CHIAVE, cosi' casse, gestione e palmare
# non vanno riconfigurati (ritrovano da soli il server al nuovo indirizzo).
#
#   esporta_server.ps1 -Cartella C:\MondoDelRisparmio\server -Destinazione E:\
#
# Crea <Destinazione>\MDR-trasloco-AAAAMMGG-hhmm con:
#   database.dump   dump completo (pg_dump -Fc): articoli, vendite, magazzino, utenti, sessioni...
#   segreti.env     segreto dei token, chiavi, password di PostgREST, token Openapi
#   conteggi.txt    righe delle tabelle principali: l'importazione controlla che tornino
#   LEGGIMI.txt     cosa fare sul PC nuovo
# ATTENZIONE: la cartella contiene i dati del negozio e le chiavi del server: tenere la chiavetta
# al sicuro e cancellare la cartella a trasloco finito.
# Passo 2 sul PC nuovo: installa_server.ps1 -Importa <cartella> (lo fa Installa.bat, ruolo Server).
# Va lanciato come amministratore (la password di postgres e' in config\, solo amministratori).
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param(
    [string]$Cartella = "C:\MondoDelRisparmio\server",
    [Parameter(Mandatory = $true)][string]$Destinazione
)
. "$PSScriptRoot\comune.ps1"
$conf = Leggi-Configurazione $Cartella

# Chiavi della configurazione che passano al PC nuovo (non i percorsi, che sono di questo PC)
$segreti = @("MDR_JWT_SECRET", "MDR_PASSWORD_AUTHENTICATOR", "MDR_ANON_KEY", "MDR_SERVICE_KEY",
             "MDR_OPENAPI_TOKEN", "MDR_OPENAPI_PIVA", "MDR_OPENAPI_URL")
# Tabelle controllate dopo l'importazione (le stesse della prova di ripristino)
$tabelle = @("articoli", "articoli_barcode", "vendite", "vendite_righe", "movimenti_magazzino", "giacenze",
             "operatori", "fatture_sdi")

if (-not (Test-Path $Destinazione)) { throw "Cartella di destinazione inesistente: $Destinazione" }
$uscita = Join-Path $Destinazione ("MDR-trasloco-" + (Get-Date -Format "yyyyMMdd-HHmm"))
New-Item -ItemType Directory -Force $uscita | Out-Null
Scrivi-Log $conf "trasloco" "Esportazione del server in $uscita"

# 1. Conteggi prima del dump: se durante l'esportazione una cassa invia una vendita, il dump ne
#    ha qualcuna in piu' e il controllo dell'importazione (>=) passa lo stesso.
$conteggi = @()
foreach ($t in $tabelle) { $conteggi += "$t=" + (Esegui-Sql $conf "select count(*) from public.$t") }
$conteggi += "auth.users=" + (Esegui-Sql $conf "select count(*) from auth.users")
$conteggi += "migrazioni=" + (Esegui-Sql $conf "select count(*) from mdr_admin.migrazioni")

# 2. Dump completo, poi controllo che si legga
$dump = Join-Path $uscita "database.dump"
& (Join-Path $conf["MDR_PGBIN"] "pg_dump.exe") -h localhost -p $conf["MDR_PGPORTA"] -U $conf["MDR_PGUTENTE"] `
    -d $conf["MDR_DATABASE"] -Fc -f $dump 2>&1 | ForEach-Object { Scrivi-Log $conf "trasloco" "pg_dump: $_" }
if ($LASTEXITCODE -ne 0) { throw "pg_dump non riuscito (codice $LASTEXITCODE)" }
$indice = & (Join-Path $conf["MDR_PGBIN"] "pg_restore.exe") --list $dump 2>&1
if ($LASTEXITCODE -ne 0) { throw "dump illeggibile: $dump" }
foreach ($t in $tabelle) {
    if (-not ($indice | Select-String -SimpleMatch "TABLE DATA public $t ")) { throw "nel dump mancano i dati di public.$t" }
}

# 3. Segreti e conteggi
$righe = @("# Trasloco del server Mondo del Risparmio: segreti da riusare sul PC nuovo. RISERVATO.")
foreach ($k in $segreti) { if ($conf[$k]) { $righe += "$k=$($conf[$k])" } }
Scrivi-Testo (Join-Path $uscita "segreti.env") ($righe -join "`r`n")
$versionePg = (Esegui-Sql $conf "show server_version").Trim()
$intestazione = @(("data=" + (Get-Date -Format "yyyy-MM-dd HH:mm")), "postgresql=$versionePg", ("impronta=" + (Impronta $dump)))
Scrivi-Testo (Join-Path $uscita "conteggi.txt") (($intestazione + $conteggi) -join "`r`n")
Scrivi-Testo (Join-Path $uscita "LEGGIMI.txt") ((@(
    "TRASLOCO DEL SERVER - MONDO DEL RISPARMIO",
    "",
    "Questa cartella contiene i dati del negozio e le chiavi del server: tenerla al sicuro e",
    "cancellarla quando il server nuovo funziona.",
    "",
    "Sul PC nuovo (Windows 10/11, 64 bit):",
    "  1. Installa.bat (o il programma di installazione), ruolo UFFICIO con il SERVER;",
    "  2. alla domanda sul trasloco indicare questa cartella.",
    "Le casse ritrovano il server da sole: stessa chiave, nessuna riconfigurazione.",
    "Il PC vecchio: reinstallarlo come CASSA (o disinstallare il server) per non avere due server."
)) -join "`r`n")

$mb = [math]::Round((Get-Item $dump).Length / 1MB, 1)
Scrivi-Log $conf "trasloco" "Esportazione riuscita: $uscita ($mb MB; $($conteggi -join ', '))"
Write-Host ""
Write-Host "Esportazione riuscita: $uscita" -ForegroundColor Green
# Ultima riga: la cartella creata (la legge chi lancia lo script)
Write-Output $uscita
