# Installa (o aggiorna) il server del negozio nativo su Windows, senza WSL e senza Docker:
#   PostgreSQL (servizio di Windows, installatore ufficiale, da installare prima)
#   + PostgREST (dati, /rest/v1) + Caddy (ingresso sulla porta 8000, login /auth/v1)
#   + attivita' pianificate: servizi all'accensione, backup all'accensione e ogni 4 ore,
#     prova di ripristino una volta al mese.
# Cassa, gestione e palmare lo usano come Supabase: stesso indirizzo, stessa chiave.
#
# Da PowerShell come amministratore, dalla cartella del progetto:
#   .\infra\windows\installa_server.ps1 -BackupCopia E:\BackupNegozio
# Si puo' rilanciare per aggiornare (nuove migrazioni, nuovi script): segreto, password e chiave
# restano quelli di prima, le casse non vanno riconfigurate.
#
# Parametri utili:
#   -Cartella      dove sta il server (predefinita C:\MondoDelRisparmio\server)
#   -PgBin         cartella bin di PostgreSQL (predefinita: la versione piu' alta in C:\Program Files\PostgreSQL)
#   -PgPassword    password dell'utente postgres scelta nell'installatore (se manca la chiede)
#   -BackupCopia   seconda cartella per i backup (disco esterno, NAS): fortemente consigliata
#   -Postgrest, -Caddy   archivi .zip gia' scaricati (installazione senza Internet)
#   -Amministratore      nome del primo amministratore (server nuovo): chiede il PIN
#   -SenzaAttivita       niente attivita' pianificate, firewall e permessi (prove)
#   -Sdi                 configura le fatture elettroniche (Openapi): chiede il token (non va
#                        scritto sulla riga di comando) e la partita IVA; senza -SdiProduzione
#                        si usa la sandbox di prova (test.invoice.openapi.com)
#   -SdiPartitaIva       partita IVA del negozio
#   -SdiProduzione       fatture vere (invoice.openapi.com): una fattura inviata non si ritira
#   -Python              python.exe da usare per il connettore SDI (predefinito: quello installato)
#   -Importa             trasloco: cartella MDR-trasloco-... creata da esporta_server.ps1 sul PC
#                        vecchio. Solo su un server nuovo: ripristina i dati e riusa segreti e
#                        chiave, cosi' casse, gestione e palmare continuano a funzionare.
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param(
    [string]$Cartella = "C:\MondoDelRisparmio\server",
    [string]$PgBin = "",
    [int]$PgPorta = 5432,
    [string]$PgUtente = "postgres",
    [string]$PgPassword = "",
    [string]$Database = "mdr",
    [int]$Porta = 8000,
    [int]$PortaPostgrest = 3000,
    [string]$BackupCopia = "",
    [string]$Postgrest = "",
    [string]$Caddy = "",
    [string]$Amministratore = "",
    [string]$PinAmministratore = "",
    [switch]$SenzaAttivita,
    [switch]$SenzaDatiIniziali,
    [switch]$Sdi,
    [string]$SdiPartitaIva = "",
    [switch]$SdiProduzione,
    [string]$Python = "",
    [string]$Importa = ""
)
. "$PSScriptRoot\comune.ps1"

# Versioni fisse, controllate con l'impronta SHA-256 dell'archivio
$VersionePostgrest = "v16.4"
$ImprontaPostgrest = "29a5b56e5a09b7168bb552ef14aa7ade40bf0a81dd0687cffa86610187b89d78"
$VersioneCaddy = "2.8.4"
$ImprontaCaddy = "2631fbe1c4f6fb08783ed6dc6ac238d6655b4c923abe2bce1433dbd7fd079630"

$progetto = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

if (-not $SenzaAttivita) {
    $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
    if (-not $admin) { throw "Eseguire PowerShell come amministratore (servono attivita' pianificate e firewall)" }
}

if (-not $PgBin) {
    $trovato = Get-ChildItem "C:\Program Files\PostgreSQL" -Directory -ErrorAction SilentlyContinue |
        Sort-Object { [int]($_.Name -replace '\D', '') } -Descending | Select-Object -First 1
    if (-not $trovato) { throw "PostgreSQL non trovato: installarlo (https://www.postgresql.org/download/windows/) o indicare -PgBin" }
    $PgBin = Join-Path $trovato.FullName "bin"
}
if (-not (Test-Path (Join-Path $PgBin "psql.exe"))) { throw "psql.exe non trovato in $PgBin" }

foreach ($d in @("bin", "config", "log", "backup", "script", "script\supabase")) {
    New-Item -ItemType Directory -Force (Join-Path $Cartella $d) | Out-Null
}

# Configurazione: quella che c'e' resta (segreto, password, chiave), si aggiunge cio' che manca
$fileConf = Join-Path $Cartella "config\server.env"
$conf = @{}
if (Test-Path $fileConf) { $conf = Leggi-Configurazione $Cartella }

function Casuale([int]$Byte) {
    $b = New-Object byte[] $Byte
    [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b)
    return ([BitConverter]::ToString($b) -replace '-', '').ToLower()
}
$conf["CARTELLA"] = $Cartella
$conf["MDR_PGBIN"] = $PgBin
$conf["MDR_PGPORTA"] = "$PgPorta"
$conf["MDR_PGUTENTE"] = $PgUtente
$conf["MDR_DATABASE"] = $Database
$conf["MDR_PORTA"] = "$Porta"
$conf["MDR_PORTA_POSTGREST"] = "$PortaPostgrest"

# Trasloco: segreti e chiave del server vecchio (prima di generarne di nuovi qui sotto)
$conteggiTrasloco = @{}
if ($Importa) {
    foreach ($f in @("database.dump", "segreti.env", "conteggi.txt")) {
        if (-not (Test-Path (Join-Path $Importa $f))) { throw "Trasloco: in $Importa manca $f (e' la cartella creata da esporta_server.ps1?)" }
    }
    foreach ($riga in Get-Content (Join-Path $Importa "conteggi.txt")) {
        if ($riga -match '^([\w.]+)=(.*)$') { $conteggiTrasloco[$matches[1]] = $matches[2].Trim() }
    }
    if ((Impronta (Join-Path $Importa "database.dump")) -ne $conteggiTrasloco["impronta"]) {
        throw "Trasloco: database.dump diverso da quello esportato (copia incompleta?): ricopiare la cartella"
    }
    foreach ($riga in Get-Content (Join-Path $Importa "segreti.env")) {
        if ($riga -match '^\s*([A-Z_]+)\s*=\s*(.*)$') { $conf[$matches[1]] = $matches[2].Trim() }
    }
    Write-Host "Trasloco da $Importa (esportato il $($conteggiTrasloco['data']))"
}
if ($BackupCopia) { $conf["MDR_BACKUP_COPIA"] = $BackupCopia }
if (-not $conf["MDR_BACKUP"]) { $conf["MDR_BACKUP"] = Join-Path $Cartella "backup" }
if (-not $conf["MDR_JWT_SECRET"]) { $conf["MDR_JWT_SECRET"] = Casuale 32 }
if (-not $conf["MDR_PASSWORD_AUTHENTICATOR"]) { $conf["MDR_PASSWORD_AUTHENTICATOR"] = Casuale 24 }

# Password di postgres: nel file pgpass (solo amministratori e SYSTEM), per backup e aggiornamenti
$pgpass = Join-Path $Cartella "config\pgpass.conf"
if ($PgPassword -or -not (Test-Path $pgpass)) {
    if (-not $PgPassword) {
        $sicura = Read-Host "Password dell'utente postgres (scelta nell'installatore di PostgreSQL)" -AsSecureString
        $PgPassword = [Runtime.InteropServices.Marshal]::PtrToStringAuto([Runtime.InteropServices.Marshal]::SecureStringToBSTR($sicura))
    }
    $esc = $PgPassword.Replace('\', '\\').Replace(':', '\:')
    Scrivi-Testo $pgpass "localhost:${PgPorta}:*:${PgUtente}:$esc`n127.0.0.1:${PgPorta}:*:${PgUtente}:$esc`n"
}
$env:PGPASSFILE = $pgpass
$env:PGCLIENTENCODING = "UTF8"
Scrivi-Configurazione $Cartella $conf

# 1. Database
Write-Host "Database..."
$nuovo = (Esegui-Sql $conf "select count(*) from pg_database where datname = $(Sql-Testo $Database)" "postgres") -eq "0"
if ($Importa -and -not $nuovo) {
    # Mai sopra un database in uso: si perderebbero le sue vendite
    if ((Esegui-Sql $conf "select count(*) from pg_namespace where nspname = 'mdr_admin'") -ne "0") {
        throw "Trasloco: su questo PC il database $Database c'e' gia' ed e' in uso. Il trasloco si importa solo su un server nuovo."
    }
    Esegui-Sql $conf "drop database $Database" "postgres" | Out-Null   # vuoto (installazione interrotta)
    $nuovo = $true
}
if ($nuovo) {
    Esegui-Sql $conf "create database $Database encoding 'UTF8' template template0" "postgres" | Out-Null
    Write-Host "  creato il database $Database"
}
if ($Importa) {
    $versione = [int]((Esegui-Sql $conf "show server_version_num" "postgres").Trim()) / 10000
    $versioneVecchia = [int](($conteggiTrasloco["postgresql"] -replace '^(\d+).*', '$1'))
    if ([math]::Floor($versione) -lt $versioneVecchia) {
        Esegui-Sql $conf "drop database $Database" "postgres" | Out-Null
        throw "Trasloco: qui c'e' PostgreSQL $([math]::Floor($versione)), il server vecchio aveva la $versioneVecchia. Installare PostgreSQL $versioneVecchia o piu' nuovo."
    }
    # Ruoli (anon, authenticated, ...) prima del ripristino, se no si perdono i permessi delle tabelle:
    # sono del server intero, base.sql li crea; lo si esegue in un database di passaggio.
    Esegui-Sql $conf "drop database if exists mdr_trasloco_ruoli" "postgres" | Out-Null
    Esegui-Sql $conf "create database mdr_trasloco_ruoli" "postgres" | Out-Null
    try { Esegui-FileSql $conf (Join-Path $PSScriptRoot "base.sql") "" "mdr_trasloco_ruoli" }
    finally { Esegui-Sql $conf "drop database if exists mdr_trasloco_ruoli" "postgres" | Out-Null }

    Write-Host "  ripristino dei dati del server vecchio..."
    $logRipristino = Join-Path $Cartella "log\trasloco_ripristino.log"
    & (Join-Path $PgBin "pg_restore.exe") -h localhost -p $PgPorta -U $PgUtente -d $Database --no-owner `
        (Join-Path $Importa "database.dump") 2>&1 | Out-File $logRipristino -Encoding UTF8
    # Errori innocui (es. "schema public esiste gia'") non fermano: conta il controllo dei dati
    $mancano = @()
    foreach ($k in $conteggiTrasloco.Keys) {
        if ($k -in @("data", "postgresql", "impronta")) { continue }
        $tabella = if ($k -eq "migrazioni") { "mdr_admin.migrazioni" } elseif ($k -like "*.*") { $k } else { "public.$k" }
        try { $n = [long](Esegui-Sql $conf "select count(*) from $tabella") } catch { $n = -1 }
        if ($n -lt [long]$conteggiTrasloco[$k]) { $mancano += "$tabella $n invece di $($conteggiTrasloco[$k])" }
    }
    $diverse = Esegui-Sql $conf "select count(*) from public.giacenze g
        left join (select articolo_id, sum(quantita) s from public.movimenti_magazzino group by 1) m on m.articolo_id = g.articolo_id
        where g.quantita <> coalesce(m.s, 0)"
    if ($diverse -ne "0") { $mancano += "giacenze diverse dai movimenti: $diverse" }
    if ($mancano) {
        Esegui-Sql $conf "drop database $Database" "postgres" | Out-Null
        throw "Trasloco NON riuscito, database tolto (dettagli in $logRipristino): $($mancano -join '; ')"
    }
    Write-Host "  dati ripristinati e controllati"
    $nuovo = $false   # niente dati iniziali: ci sono quelli del negozio
}

# 2. Script e migrazioni nella cartella del server (le attivita' non dipendono dal progetto)
Copy-Item (Join-Path $PSScriptRoot "*") (Join-Path $Cartella "script") -Include *.ps1, *.sql, Caddyfile -Force
Remove-Item (Join-Path $Cartella "script\supabase\migrations") -Recurse -Force -ErrorAction SilentlyContinue
Copy-Item (Join-Path $progetto "supabase\migrations") (Join-Path $Cartella "script\supabase\migrations") -Recurse -Force
Copy-Item (Join-Path $progetto "supabase\seed.sql") (Join-Path $Cartella "script\supabase") -Force
# Connettore SDI: lo stesso programma della versione Linux, avviato da connettore_sdi.ps1
Copy-Item (Join-Path $progetto "infra\connettore-sdi\connettore_sdi.py") (Join-Path $Cartella "script") -Force
$script = Join-Path $Cartella "script"

# 3. Base "come Supabase", migrazioni (con backup se il database era gia' in uso), dati iniziali, login
Esegui-FileSql $conf (Join-Path $script "base.sql")
$argomenti = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", (Join-Path $script "applica_migrazioni.ps1"), "-Cartella", $Cartella)
if ($nuovo -and -not $SenzaDatiIniziali) { $argomenti += "-Seed" }
& powershell @argomenti
if ($LASTEXITCODE -ne 0) { throw "Migrazioni non riuscite" }

# Versione del server: la dice a casse e gestione (/mdr/presentazione), che non passano a una
# versione piu' nuova. Si scrive solo adesso, a migrazioni riuscite.
$fileVersione = Join-Path $progetto "versione.txt"
if (Test-Path $fileVersione) { $conf["MDR_VERSIONE"] = (Get-Content $fileVersione -TotalCount 1).Trim() }
elseif ((Test-Path (Join-Path $progetto "CMakeLists.txt")) -and
        (Get-Content (Join-Path $progetto "CMakeLists.txt") -Raw) -match 'VERSION\s+(\d+\.\d+\.\d+)') { $conf["MDR_VERSIONE"] = $matches[1] }

# 4. Segreto dei JWT e password con cui si collega PostgREST
Esegui-Sql $conf ("alter role authenticator with login password {0}" -f (Sql-Testo $conf["MDR_PASSWORD_AUTHENTICATOR"])) | Out-Null
Esegui-Sql $conf ("insert into accesso.configurazione (chiave, valore) values ('jwt_secret', {0}) " -f (Sql-Testo $conf["MDR_JWT_SECRET"]) +
                  "on conflict (chiave) do update set valore = excluded.valore") | Out-Null
if (-not $conf["MDR_ANON_KEY"]) {
    # Come Supabase: la chiave anon e' un JWT con ruolo anon (scadenza 2100)
    # (niente virgolette doppie: PowerShell 5.1 le toglie dagli argomenti dei programmi)
    $conf["MDR_ANON_KEY"] = (Esegui-Sql $conf "select accesso.firma(jsonb_build_object('role', 'anon', 'iss', 'mdr', 'exp', 4102444800))").Trim()
}
# Chiave service_role per il connettore SDI (come SERVICE_ROLE_KEY di Supabase): resta in config\
if (-not $conf["MDR_SERVICE_KEY"]) {
    $conf["MDR_SERVICE_KEY"] = (Esegui-Sql $conf "select accesso.firma(jsonb_build_object('role', 'service_role', 'iss', 'mdr', 'exp', 4102444800))").Trim()
}

# Python per il connettore SDI. L'attivita' gira come SYSTEM, che non ha il PATH dell'utente:
# si salva il percorso completo. Mai lo "python.exe" finto di WindowsApps (apre lo Store).
function Trova-Python {
    $candidati = @()
    $py = Get-Command py -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($py) { $candidati += (& $py.Source -3 -c "import sys; print(sys.executable)" 2>$null) }
    $candidati += Get-Command python, python3 -ErrorAction SilentlyContinue | ForEach-Object { $_.Source }
    $candidati += Get-ChildItem "C:\Program Files\Python3*\python.exe", "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | ForEach-Object { $_.FullName }
    foreach ($c in $candidati) {
        if (-not $c -or $c -like "*WindowsApps*" -or -not (Test-Path $c)) { continue }
        $versione = & $c -c "import sys; print(sys.version_info[0])" 2>$null
        if ($versione -eq "3") { return $c }
    }
    return ""
}
if ($Python) { $conf["MDR_PYTHON"] = $Python }
elseif (-not $conf["MDR_PYTHON"] -or -not (Test-Path $conf["MDR_PYTHON"])) { $conf["MDR_PYTHON"] = Trova-Python }

# Fatture elettroniche (Openapi): solo con -Sdi; il token si chiede senza mostrarlo
if ($Sdi) {
    $sicuro = Read-Host "Token di Openapi (prodotto Invoice; Invio = lascia quello di prima)" -AsSecureString
    $token = [Runtime.InteropServices.Marshal]::PtrToStringAuto([Runtime.InteropServices.Marshal]::SecureStringToBSTR($sicuro))
    if ($token) { $conf["MDR_OPENAPI_TOKEN"] = $token.Trim() }
    if (-not $SdiPartitaIva -and -not $conf["MDR_OPENAPI_PIVA"]) { $SdiPartitaIva = Read-Host "Partita IVA del negozio (11 cifre)" }
    if ($SdiPartitaIva) {
        $SdiPartitaIva = $SdiPartitaIva.Trim() -replace '^IT', ''
        if ($SdiPartitaIva -notmatch '^\d{11}$') { throw "Partita IVA non valida: $SdiPartitaIva (servono 11 cifre)" }
        $conf["MDR_OPENAPI_PIVA"] = $SdiPartitaIva
    }
    $conf["MDR_OPENAPI_URL"] = if ($SdiProduzione) { "https://invoice.openapi.com" } else { "https://test.invoice.openapi.com" }
    if (-not $conf["MDR_OPENAPI_TOKEN"]) { Write-Host "ATTENZIONE: nessun token Openapi: il connettore SDI resta fermo" }
}
Scrivi-Configurazione $Cartella $conf

# Primo amministratore (solo se non ce n'e' gia' uno): dalla gestione si creano poi gli altri
if ($Amministratore) {
    if (-not $PinAmministratore) {
        $sicura = Read-Host "PIN per $Amministratore (da 4 a 8 cifre)" -AsSecureString
        $PinAmministratore = [Runtime.InteropServices.Marshal]::PtrToStringAuto([Runtime.InteropServices.Marshal]::SecureStringToBSTR($sicura))
    }
    # In un file e non sulla riga di comando: il PIN si leggerebbe nell'elenco dei processi
    $temp = [System.IO.Path]::GetTempFileName()
    Scrivi-Testo $temp ("select accesso.crea_primo_amministratore({0}, {1});" -f (Sql-Testo $Amministratore), (Sql-Testo $PinAmministratore))
    # Un errore qui (es. amministratore gia' presente in un aggiornamento) non ferma l'installazione
    try {
        Esegui-FileSql $conf $temp
        Write-Host "  amministratore $Amministratore creato"
    } catch {
        Write-Host "ATTENZIONE: amministratore non creato: $(($_ -replace '(?s).*ERROR:\s*', '') -replace '(?s)\s*(CONTEXT|CONTESTO).*', '')"
    } finally {
        Remove-Item $temp -ErrorAction SilentlyContinue
    }
}

# 5. PostgREST e Caddy
function Installa-Programma([string]$Nome, [string]$Url, [string]$Impronta, [string]$Locale) {
    $exe = Join-Path $Cartella "bin\$Nome.exe"
    $marcatore = Join-Path $Cartella "bin\$Nome.impronta"
    if ((Test-Path $exe) -and (Test-Path $marcatore) -and ((Get-Content $marcatore) -eq $Impronta)) { return }
    $zip = $Locale
    if (-not $zip) {
        $zip = Join-Path $env:TEMP "$Nome-mdr.zip"
        Write-Host "Scarico $Nome..."
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing $Url -OutFile $zip
    }
    if ((Impronta $zip) -ne $Impronta) { throw "$Nome : archivio diverso da quello atteso (impronta sbagliata), non lo uso" }
    $temp = Join-Path $env:TEMP "$Nome-mdr"
    Remove-Item $temp -Recurse -Force -ErrorAction SilentlyContinue
    Expand-Archive $zip $temp -Force
    & (Join-Path $PSScriptRoot "avvia_servizi.ps1") -Cartella $Cartella -Ferma | Out-Null
    Copy-Item (Join-Path $temp "$Nome.exe") $exe -Force
    Scrivi-Testo $marcatore $Impronta
    Write-Host "  $Nome installato"
}
Installa-Programma "postgrest" "https://github.com/PostgREST/postgrest/releases/download/$VersionePostgrest/postgrest-$VersionePostgrest-windows-x86-64.zip" $ImprontaPostgrest $Postgrest
Installa-Programma "caddy" "https://github.com/caddyserver/caddy/releases/download/v$VersioneCaddy/caddy_${VersioneCaddy}_windows_amd64.zip" $ImprontaCaddy $Caddy

Scrivi-Testo (Join-Path $Cartella "config\postgrest.conf") (@(
    "# Scritto da installa_server.ps1"
    "db-uri = `"postgres://authenticator:$($conf['MDR_PASSWORD_AUTHENTICATOR'])@localhost:$PgPorta/$Database`""
    "db-schemas = `"public,accesso`""
    "db-anon-role = `"anon`""
    "db-extra-search-path = `"public, extensions`""
    "db-pool = 10"
    "jwt-secret = `"$($conf['MDR_JWT_SECRET'])`""
    "server-host = `"127.0.0.1`""
    "server-port = $PortaPostgrest"
    "log-level = `"error`""
) -join "`n")
Copy-Item (Join-Path $script "Caddyfile") (Join-Path $Cartella "config\Caddyfile") -Force

# Indirizzi e chiave da mettere nelle Impostazioni di cassa e gestione (e nel QR del palmare)
# (senza le schede virtuali di WSL e Hyper-V, che le casse non raggiungono)
$indirizzi = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -notlike "127.*" -and $_.IPAddress -notlike "169.254.*" -and
                   $_.InterfaceAlias -notlike "vEthernet*" -and $_.InterfaceAlias -notlike "*WSL*" } | ForEach-Object { $_.IPAddress }
if (-not $indirizzi) { $indirizzi = @("<indirizzo di questo PC>") }
$righe = @("Server Mondo del Risparmio")
foreach ($ip in $indirizzi) { $righe += "server = http://${ip}:$Porta" }
$righe += "anon_key = $($conf['MDR_ANON_KEY'])"
Scrivi-Testo (Join-Path $Cartella "config\chiavi.txt") ($righe -join "`r`n")

# 6. Attivita' pianificate, firewall, permessi della configurazione
if (-not $SenzaAttivita) {
    $ps = "powershell.exe"
    $comune = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File"
    $utente = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest

    $azione = New-ScheduledTaskAction -Execute $ps -Argument "$comune `"$script\avvia_servizi.ps1`" -Cartella `"$Cartella`""
    $imp = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -StartWhenAvailable
    Register-ScheduledTask -TaskName "MDR Server" -Action $azione -Trigger (New-ScheduledTaskTrigger -AtStartup) -Principal $utente -Settings $imp -Force | Out-Null
    # mdr-gestione avvia il server quando si apre (schtasks /Run) senza essere amministratore: gli
    # utenti del PC (S-1-5-11, AU) possono leggere e avviare questa attivita', non modificarla.
    # Va rifatto a ogni installazione: -Force ricrea l'attivita' con i permessi predefiniti.
    try {
        $pianificatore = New-Object -ComObject Schedule.Service
        $pianificatore.Connect()
        $attivitaServer = $pianificatore.GetFolder("\").GetTask("MDR Server")
        $sd = $attivitaServer.GetSecurityDescriptor(4)   # 4 = solo la DACL
        if ($sd -notlike "*(A;;GRGX;;;AU)*") { $attivitaServer.SetSecurityDescriptor($sd + "(A;;GRGX;;;AU)", 0) }
    } catch {
        Write-Host "ATTENZIONE: la gestione non potra' avviare il server da sola ($($_.Exception.Message))"
    }

    # Backup: 5 minuti dopo l'accensione e poi ogni 4 ore a orario. Non basta l'accensione: con l'avvio
    # rapido di Windows (spegnere e riaccendere) AtStartup non scatta, e reinstallando il conto riparte da
    # zero. Se all'orario il PC era spento la copia si fa appena torna acceso (StartWhenAvailable).
    $accensione = New-ScheduledTaskTrigger -AtStartup
    $accensione.Delay = "PT5M"
    $partenza = @($accensione, (New-ScheduledTaskTrigger -Once -At (Get-Date).Date.AddMinutes(30) -RepetitionInterval (New-TimeSpan -Hours 4)))
    $azione = New-ScheduledTaskAction -Execute $ps -Argument "$comune `"$script\backup.ps1`" -Cartella `"$Cartella`""
    $imp = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Hours 1) -StartWhenAvailable
    Register-ScheduledTask -TaskName "MDR Backup" -Action $azione -Trigger $partenza -Principal $utente -Settings $imp -Force | Out-Null

    # Prova di ripristino: a ogni accensione e una volta al giorno, la fa davvero una volta al mese
    $accensione = New-ScheduledTaskTrigger -AtStartup
    $accensione.Delay = "PT20M"
    $partenza = @($accensione, (New-ScheduledTaskTrigger -Daily -At (Get-Date).Date.AddHours(14)))
    $azione = New-ScheduledTaskAction -Execute $ps -Argument "$comune `"$script\prova_ripristino.ps1`" -Cartella `"$Cartella`""
    Register-ScheduledTask -TaskName "MDR Prova ripristino" -Action $azione -Trigger $partenza -Principal $utente -Settings $imp -Force | Out-Null

    # Connettore SDI: all'accensione, dopo il server; se si ferma per un errore riparte da solo.
    # Senza token Openapi resta acceso in attesa che la gestione colleghi l'account.
    $partenza = New-ScheduledTaskTrigger -AtStartup
    $partenza.Delay = "PT2M"
    $azione = New-ScheduledTaskAction -Execute $ps -Argument "$comune `"$script\connettore_sdi.ps1`" -Cartella `"$Cartella`""
    $imp = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 5) -StartWhenAvailable
    Register-ScheduledTask -TaskName "MDR Connettore SDI" -Action $azione -Trigger $partenza -Principal $utente -Settings $imp -Force | Out-Null

    if (-not (Get-NetFirewallRule -DisplayName "Mondo del Risparmio server" -ErrorAction SilentlyContinue)) {
        New-NetFirewallRule -DisplayName "Mondo del Risparmio server" -Direction Inbound -Protocol TCP -LocalPort $Porta `
            -Action Allow -Profile Private, Domain | Out-Null
    }
    # Segreti leggibili solo da amministratori (S-1-5-32-544) e SYSTEM (S-1-5-18)
    & icacls (Join-Path $Cartella "config") /inheritance:r /grant:r "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-18:(OI)(CI)F" | Out-Null
    if ($LASTEXITCODE -ne 0) { Write-Host "ATTENZIONE: permessi della cartella config non impostati" }

    # Aggiornamento: PostgREST e Caddy gia' accesi terrebbero la configurazione vecchia fino alla
    # prossima accensione del PC. Si fermano (prima l'attivita', che li riavvierebbe) e ripartono.
    Stop-ScheduledTask -TaskName "MDR Server" -ErrorAction SilentlyContinue
    & (Join-Path $script "avvia_servizi.ps1") -Cartella $Cartella -Ferma | Out-Null
    Start-ScheduledTask -TaskName "MDR Server"
    # Connettore riavviato con la configurazione nuova (Register -Force non ferma quello in corsa)
    if ($conf["MDR_PYTHON"]) {
        Stop-ScheduledTask -TaskName "MDR Connettore SDI" -ErrorAction SilentlyContinue
        Start-ScheduledTask -TaskName "MDR Connettore SDI"
    }
}

Write-Host ""
Write-Host "Server pronto. Nelle Impostazioni di cassa e gestione:"
Get-Content (Join-Path $Cartella "config\chiavi.txt") | Select-Object -Skip 1 | ForEach-Object { Write-Host "  $_" }
if (-not $conf["MDR_PYTHON"]) {
    Write-Host "ATTENZIONE: Python 3 non trovato, senza le fatture elettroniche non partono: installarlo (per tutti gli utenti) e rilanciare" -ForegroundColor Yellow
} elseif (-not $conf["MDR_OPENAPI_TOKEN"]) {
    Write-Host "Fatture elettroniche: si collegano dalla gestione (scheda Fatture, Collega le fatture)"
} else {
    $ambiente = if ($conf["MDR_OPENAPI_URL"] -like "*test.*") { "PROVA (sandbox): non arrivano allo SDI" } else { "PRODUZIONE" }
    Write-Host "Fatture elettroniche: $ambiente; log in $Cartella\log\connettore-sdi.log"
}
if (-not $conf["MDR_BACKUP_COPIA"]) {
    Write-Host "ATTENZIONE: nessuna seconda copia dei backup (-BackupCopia): un guasto del disco li perderebbe tutti"
}
