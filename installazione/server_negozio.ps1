# Installa (o aggiorna) il SERVER DEL NEGOZIO su questo PC: PostgreSQL, PostgREST, Caddy e le
# attivita' pianificate (avvio all'accensione, backup). Lo lancia installa.ps1 quando si risponde S
# a "Questo PC fa da server del negozio?", in una finestra da amministratore.
#
# Fa da solo quello che si faceva a mano (infra\windows\README.md):
#   1. PostgreSQL 17 con winget, se non c'e' (password di postgres generata, nessuna domanda);
#   2. server\infra\windows\installa_server.ps1 (database, migrazioni, servizi, attivita');
#   3. controlla che la rete sia "Privata" (con "Pubblica" le casse non vedono il server).
# Dopo: la gestione su questo PC avvia il server quando si apre, le casse lo trovano da sole.
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param(
    [string]$Sorgente = (Join-Path $PSScriptRoot "server"),
    [string]$Cartella = "C:\MondoDelRisparmio\server",
    [int]$Porta = 8000,
    [string]$Importa = "",          # trasloco: cartella MDR-trasloco-... (esporta_server.ps1 sul PC vecchio)
    [string]$Amministratore = "",   # nome del primo amministratore (senza domande)
    [string]$FilePin = "",          # PIN dell'amministratore in un file (letto e cancellato subito)
    [string]$BackupCopia = "",
    [switch]$SenzaDomande,         # per il programma di installazione grafico: tutto dai parametri
    [string]$FileEsito = "",       # aggiornamento da aggiorna.ps1: qui si scrive "OK" oppure "ERRORE|motivo"
    [switch]$RetePrivata           # con -SenzaDomande: rete Pubblica -> Privata senza chiedere
)

$ErrorActionPreference = "Continue"
# Dal programma di installazione grafico la finestra si chiude da sola: resta il registro
if ($SenzaDomande) { Start-Transcript -Path (Join-Path $env:TEMP "mdr_server_negozio.log") -Force | Out-Null }
$PinAmministratore = ""
if ($FilePin -and (Test-Path $FilePin)) {
    $PinAmministratore = [System.IO.File]::ReadAllText($FilePin).Trim()
    Remove-Item -Force $FilePin -ErrorAction SilentlyContinue
}

function Esito([string]$testo) {
    if ($FileEsito) { [System.IO.File]::WriteAllText($FileEsito, $testo, (New-Object System.Text.UTF8Encoding($false))) }
}
function Termina([int]$codice) {
    Write-Host ""
    if (-not $SenzaDomande) { Read-Host "Premere Invio per chiudere questa finestra" | Out-Null }
    exit $codice
}
function Errore([string]$testo) {
    Write-Host ""
    Write-Host "ERRORE: $testo" -ForegroundColor Red
    Esito "ERRORE|$testo"
    Termina 1
}

Write-Host "Mondo del Risparmio - server del negozio su questo PC"
Write-Host ""

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Errore "servono i permessi di amministratore (rilanciare Installa.bat e accettare la richiesta di Windows)." }
$installa = Join-Path $Sorgente "infra\windows\installa_server.ps1"
if (-not (Test-Path $installa)) { Errore "cartella 'server' non trovata accanto a Installa.bat: estrarre tutto lo zip." }

$nuovo = -not (Test-Path (Join-Path $Cartella "config\server.env"))

# Aggiornamento: una copia dei dati sempre, anche se non ci sono migrazioni nuove. Senza copia
# non si tocca niente.
if ($FileEsito) {
    if ($nuovo) { Errore "configurazione del server non trovata in $Cartella." }
    Write-Host "Copia dei dati prima dell'aggiornamento..."
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Sorgente "infra\windows\backup.ps1") -Cartella $Cartella
    if ($LASTEXITCODE -ne 0) {
        Errore "la copia dei dati non e' riuscita (se si usa un disco esterno per la seconda copia, controllare che sia collegato)."
    }
}

# Porta 8000 occupata da un altro programma (es. il server di sviluppo): Caddy non partirebbe.
$occupata = Get-NetTCPConnection -LocalPort $Porta -State Listen -ErrorAction SilentlyContinue |
    Where-Object { (Get-Process -Id $_.OwningProcess -ErrorAction SilentlyContinue).ProcessName -ne "caddy" } |
    Select-Object -First 1
if ($occupata) {
    $nome = (Get-Process -Id $occupata.OwningProcess -ErrorAction SilentlyContinue).ProcessName
    Errore "la porta $Porta e' gia' usata da '$nome' (server di sviluppo? fermarlo con strumenti\server-sviluppo\avvia.ps1 -Ferma) e riprovare."
}

# 1. PostgreSQL
$parametri = @{ Cartella = $Cartella; Porta = $Porta }
$pg = Get-ChildItem "C:\Program Files\PostgreSQL" -Directory -ErrorAction SilentlyContinue |
    Where-Object { Test-Path (Join-Path $_.FullName "bin\psql.exe") } |
    Sort-Object { [int]($_.Name -replace '\D', '') } -Descending | Select-Object -First 1
if (-not $pg) {
    $winget = Get-Command winget -ErrorAction SilentlyContinue
    if (-not $winget) {
        Errore "PostgreSQL non c'e' e manca winget per installarlo: installare PostgreSQL 17 da https://www.postgresql.org/download/windows/ e rilanciare."
    }
    # Password di postgres casuale: installa_server.ps1 la salva in config\pgpass.conf (solo
    # amministratori e SYSTEM), non serve ricordarla.
    $b = New-Object byte[] 24
    [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b)
    $password = ([BitConverter]::ToString($b) -replace '-', '').ToLower()
    Write-Host "Installo PostgreSQL 17 (serve Internet, qualche minuto)..."
    $opzioni = "--mode unattended --unattendedmodeui none --superpassword $password --serverport 5432 --disable-components pgAdmin,stackbuilder"
    & $winget.Source install --id PostgreSQL.PostgreSQL.17 -e --source winget --silent `
        --accept-package-agreements --accept-source-agreements --override $opzioni
    $pg = Get-ChildItem "C:\Program Files\PostgreSQL" -Directory -ErrorAction SilentlyContinue |
        Where-Object { Test-Path (Join-Path $_.FullName "bin\psql.exe") } | Select-Object -First 1
    if (-not $pg) { Errore "installazione di PostgreSQL non riuscita (codice $LASTEXITCODE)." }
    $parametri["PgPassword"] = $password
    Write-Host "PostgreSQL installato in $($pg.FullName)"
} else {
    Write-Host "PostgreSQL gia' presente: $($pg.FullName)"
}
$parametri["PgBin"] = Join-Path $pg.FullName "bin"

# 2. Primo amministratore (solo server nuovo) e seconda copia dei backup
#    Trasloco da un altro PC: i dati (utenti compresi) arrivano dalla cartella esportata.
if ($nuovo -and -not $Importa -and -not $SenzaDomande) {
    Write-Host ""
    Write-Host "Trasloco: se il server c'era gia' su un altro PC, li' si e' fatto 'Esporta il server'."
    $Importa = (Read-Host "Cartella MDR-trasloco-... da importare (Invio = server nuovo, senza dati)").Trim().Trim('"')
}
if ($Importa) {
    if (-not (Test-Path (Join-Path $Importa "database.dump"))) { Errore "in '$Importa' non c'e' database.dump: indicare la cartella MDR-trasloco-... creata sul PC vecchio." }
    if (-not $nuovo) { Errore "su questo PC il server c'e' gia': il trasloco si importa solo su un PC senza server." }
    $parametri["Importa"] = $Importa
} elseif ($nuovo) {
    if (-not $Amministratore -and -not $SenzaDomande) {
        Write-Host ""
        Write-Host "Primo amministratore: con lui si entra nella gestione e si creano gli altri utenti."
        $Amministratore = (Read-Host "Nome dell'amministratore (es. Mario)").Trim()
    }
    if ($Amministratore) {
        $parametri["Amministratore"] = $Amministratore
        if ($PinAmministratore) { $parametri["PinAmministratore"] = $PinAmministratore }
    }
}
if ($nuovo -and -not $BackupCopia -and -not $SenzaDomande) {
    $BackupCopia = (Read-Host "Cartella per la seconda copia dei backup, su disco esterno o NAS (Invio = nessuna)").Trim()
}
if ($BackupCopia) { $parametri["BackupCopia"] = $BackupCopia }

Write-Host ""
try {
    & $installa @parametri
} catch {
    Errore "installazione del server non riuscita: $_"
}
if (-not (Get-ScheduledTask -TaskName "MDR Server" -ErrorAction SilentlyContinue)) {
    Errore "attivita' 'MDR Server' non creata: installazione incompleta."
}

# 3. Rete "Pubblica": il firewall del server vale solo per le reti private, le casse non lo vedrebbero.
$pubbliche = Get-NetConnectionProfile -ErrorAction SilentlyContinue | Where-Object { $_.NetworkCategory -eq "Public" }
foreach ($rete in $pubbliche) {
    Write-Host ""
    Write-Host "ATTENZIONE: la rete '$($rete.Name)' ($($rete.InterfaceAlias)) e' impostata come Pubblica:" -ForegroundColor Yellow
    Write-Host "le casse non possono collegarsi a questo server." -ForegroundColor Yellow
    $r = if ($SenzaDomande) { if ($RetePrivata) { "S" } else { "N" } } else { Read-Host "E' la rete del negozio? Impostarla come Privata adesso? (S/N)" }
    if ($r -match '^[sS]') {
        try {
            Set-NetConnectionProfile -InterfaceIndex $rete.InterfaceIndex -NetworkCategory Private -ErrorAction Stop
            Write-Host "Rete '$($rete.Name)' impostata come Privata."
        } catch {
            Write-Host "Non riuscito: impostarla a mano (Impostazioni > Rete > Proprieta' > Privata)." -ForegroundColor Yellow
        }
    }
}

Write-Host ""
Write-Host "Server del negozio pronto. Parte da solo all'accensione del PC e quando si apre la gestione." -ForegroundColor Green
Write-Host "Casse e gestione degli altri PC lo trovano da sole (prima installazione > Cerca il server)."
Esito "OK"
Termina 0
