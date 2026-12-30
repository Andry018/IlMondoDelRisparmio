# Installa un aggiornamento gia' scaricato e verificato (firma controllata dal programma).
# Lo lancia mdr-cassa o mdr-gestione, da una copia in TEMP, subito prima di chiudersi:
#   1. aspetta che il programma (e l'altro, se aperto) sia chiuso: il pacchetto li sostituisce entrambi
#   2. estrae lo zip in <Cartella>.nuova
#      Sul PC del server aggiorna prima il server (copia dei dati, database, servizi) con
#      server_negozio.ps1: Windows chiede il permesso. Se non riesce i programmi restano quelli di prima
#   3. sposta la versione attuale in <Cartella>.precedente e mette la nuova al suo posto
#   4. riavvia lo stesso programma e aspetta che confermi l'avvio (file <Dati>\avvio_ok)
#      (sullo schermo resta una finestra "Aggiornamento in corso"; com'e' andata lo dice il
#      programma quando riparte: file <Dati>\aggiornamenti\esito.txt)
#   5. se non conferma: rimette la versione precedente, la riavvia e segna la versione come fallita
# Vendite e impostazioni stanno in <Dati> e non vengono toccate.
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param(
    [Parameter(Mandatory = $true)][string]$Zip,
    [Parameter(Mandatory = $true)][string]$Cartella,
    [Parameter(Mandatory = $true)][string]$Dati,
    [string]$Versione = "",
    [int]$IdCassa = 0,                # processo che ha lanciato l'aggiornamento
    [string]$Programma = "mdr-cassa.exe",   # da riavviare (mdr-cassa.exe o mdr-gestione.exe)
    [string]$Argomenti = "--schermo-intero",
    [string]$ArgomentiB64 = "",    # dalla cassa: base64 UTF-8 (un valore che inizia con "--" confonde PowerShell)
    [int]$AttesaAvvio = 90,
    [string]$AttivitaServer = "MDR Server",   # se c'e', questo e' il PC del server
    [switch]$ProvaServer                      # prove: server presente, niente permessi di amministratore
)

$ErrorActionPreference = "Stop"
# Fuori dalla cartella del programma: se fosse la cartella corrente, Windows non la lascerebbe
# spostare e lo scambio fallirebbe sempre ("e' in uso"). Successo con la 0.3.0.
Set-Location -LiteralPath ([IO.Path]::GetTempPath())
[Environment]::CurrentDirectory = [IO.Path]::GetTempPath()   # quella del processo: Set-Location non la cambia
if ($ArgomentiB64) { $Argomenti = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($ArgomentiB64)).Trim() }
$Cartella = $Cartella.TrimEnd('\')
$registro = Join-Path $Dati "aggiornamento.log"
$nuova = "$Cartella.nuova"
$precedente = "$Cartella.precedente"
$conferma = Join-Path $Dati "avvio_ok"

function Scrivi([string]$testo) {
    $riga = "{0}  {1}" -f (Get-Date -Format "yyyy-MM-dd HH:mm:ss"), $testo
    Add-Content -Path $registro -Value $riga -Encoding UTF8
    Write-Host $riga
}

# Finestra piccola: l'aggiornamento del server dura qualche minuto e il PC non va spento.
# Se non si riesce a mostrarla si va avanti lo stesso.
$finestra = $null
$scritta = $null
# Le scritte per l'utente con gli accenti veri (questo file e' solo ASCII)
function Accenti([string]$testo) {
    $testo = $testo -creplace "\be'", [string][char]0xE8 -creplace "Si'", ("S" + [char]0xEC) -creplace "puo'", ("pu" + [char]0xF2)
    return $testo -creplace "perche'", ("perch" + [char]0xE9) -creplace "gia'", ("gi" + [char]0xE0)
}
function Mostra([string]$testo) {
    try {
        if (-not $script:finestra) {
            Add-Type -AssemblyName System.Windows.Forms, System.Drawing
            $f = New-Object System.Windows.Forms.Form
            $f.Text = "Mondo del Risparmio"
            $f.ClientSize = New-Object System.Drawing.Size(520, 190)
            $f.StartPosition = "CenterScreen"
            $f.FormBorderStyle = "FixedDialog"
            $f.ControlBox = $false
            $f.TopMost = $true
            $f.BackColor = [System.Drawing.Color]::White
            $titolo = New-Object System.Windows.Forms.Label
            $titolo.Text = "Aggiornamento in corso"
            $titolo.Font = New-Object System.Drawing.Font("Segoe UI", 16, [System.Drawing.FontStyle]::Bold)
            $titolo.SetBounds(24, 18, 472, 36)
            $script:scritta = New-Object System.Windows.Forms.Label
            $script:scritta.Font = New-Object System.Drawing.Font("Segoe UI", 11)
            $script:scritta.SetBounds(24, 62, 472, 72)
            $barra = New-Object System.Windows.Forms.ProgressBar
            $barra.Style = "Marquee"
            $barra.SetBounds(24, 146, 472, 18)
            $f.Controls.AddRange(@($titolo, $script:scritta, $barra))
            $script:finestra = $f
            # Lo script parte nascosto: Windows puo' ignorare la prima richiesta di mostrare una finestra
            $f.Show()
            $f.Hide()
            $f.Show()
            $f.Activate()
        }
        $script:scritta.Text = Accenti $testo
        [System.Windows.Forms.Application]::DoEvents()
    } catch {}
}
function Attendi([int]$millisecondi) {
    for ($t = 0; $t -lt $millisecondi; $t += 100) {
        if ($script:finestra) { [System.Windows.Forms.Application]::DoEvents() }
        Start-Sleep -Milliseconds 100
    }
}
function Chiudi-Finestra {
    if ($script:finestra) { $script:finestra.Close(); $script:finestra = $null }
}

# Il programma lo legge quando riparte, lo mostra e lo cancella: "OK|testo" o "ERRORE|testo"
function Lascia-Esito([string]$tipo, [string]$testo) {
    try {
        $file = Join-Path $Dati "aggiornamenti\esito.txt"
        New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null
        [System.IO.File]::WriteAllText($file, "$tipo|$(Accenti $testo)", (New-Object System.Text.UTF8Encoding($false)))
    } catch { Scrivi "esito non salvato: $($_.Exception.Message)" }
}

# Riapre la versione di prima. --dopo-aggiornamento: senza, ritroverebbe il pacchetto pronto e
# ricomincerebbe subito da capo, all'infinito.
function Riapri-Com-Era([string]$motivo) {
    Lascia-Esito "ERRORE" $motivo
    Chiudi-Finestra
    Avvia $Cartella ("$Argomenti --dopo-aggiornamento").Trim() | Out-Null
}

function Avvia([string]$cartellaProgramma, [string]$argomenti) {
    $exe = Join-Path $cartellaProgramma $Programma
    if ($argomenti) {
        return Start-Process -FilePath $exe -ArgumentList $argomenti -WorkingDirectory $cartellaProgramma -PassThru
    }
    return Start-Process -FilePath $exe -WorkingDirectory $cartellaProgramma -PassThru
}

New-Item -ItemType Directory -Force $Dati | Out-Null
Scrivi "Aggiornamento $Versione da $Zip"

# 1. La cassa deve essere chiusa (si e' chiusa da sola dopo aver lanciato questo script).
if ($IdCassa -gt 0) {
    try { Wait-Process -Id $IdCassa -Timeout 60 -ErrorAction Stop } catch {}
    if (Get-Process -Id $IdCassa -ErrorAction SilentlyContinue) {
        Scrivi "ERRORE: il programma non si e' chiuso, aggiornamento rimandato"
        exit 1
    }
}
# Nessun programma della cartella deve restare aperto (i file sarebbero bloccati).
for ($i = 0; $i -lt 60; $i++) {
    $aperti = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$Cartella\", [StringComparison]::OrdinalIgnoreCase) })
    if ($aperti.Count -eq 0) { break }
    Start-Sleep -Seconds 1
}
if ($aperti.Count -gt 0) {
    Scrivi "ERRORE: $($aperti[0].ProcessName) ancora aperto, aggiornamento rimandato"
    Riapri-Com-Era "Un altro programma della cassa o della gestione era ancora aperto. Non e' cambiato niente: chiuderlo e riprovare."
    exit 1
}

# 2. Estrazione.
Mostra "Preparo la versione $Versione. Non spegnere il computer."
try {
    if (Test-Path $nuova) { Remove-Item -Recurse -Force $nuova }
    Expand-Archive -Path $Zip -DestinationPath $nuova -Force
    $exeNuovo = Get-ChildItem $nuova -Recurse -Filter $Programma | Where-Object { $_.Directory.Name -eq "app" } | Select-Object -First 1
    if (-not $exeNuovo) { throw "pacchetto senza app\$Programma" }
    $appNuova = $exeNuovo.Directory.FullName
    $radiceNuova = $exeNuovo.Directory.Parent.FullName
} catch {
    Scrivi "ERRORE estrazione: $($_.Exception.Message). Resta la versione attuale."
    if (Test-Path $nuova) { Remove-Item -Recurse -Force $nuova -ErrorAction SilentlyContinue }
    Riapri-Com-Era "Il pacchetto della versione $Versione non si apre. Resta la versione di prima."
    exit 1
}

# 2b. PC del server: prima il server, poi i programmi. Il server nuovo va d'accordo con i programmi
#     di prima (casse comprese), il contrario no.
$conServer = $ProvaServer -or [bool](Get-ScheduledTask -TaskName $AttivitaServer -ErrorAction SilentlyContinue)
if ($conServer) {
    $scriptServer = Join-Path $radiceNuova "server_negozio.ps1"
    $fileEsito = Join-Path ([IO.Path]::GetTempPath()) "mdr_esito_server.txt"
    Remove-Item -Force $fileEsito -ErrorAction SilentlyContinue
    $motivo = ""
    try {
        if (-not (Test-Path $scriptServer)) { throw "nel pacchetto manca il server" }
        Scrivi "Aggiorno prima il server del negozio"
        Mostra "Copio i dati e aggiorno il server: qualche minuto.`r`nSe Windows chiede il permesso, toccare Si'.`r`nNon spegnere il computer."
        $opzioni = @{ FilePath = "powershell.exe"; PassThru = $true; WindowStyle = "Hidden"
            ArgumentList = "-NoProfile -ExecutionPolicy Bypass -File `"$scriptServer`" -SenzaDomande -FileEsito `"$fileEsito`"" }
        if (-not $ProvaServer) { $opzioni["Verb"] = "RunAs" }
        $lavoro = Start-Process @opzioni
        while (-not $lavoro.HasExited) { Attendi 500 }
        $esito = if (Test-Path $fileEsito) { [System.IO.File]::ReadAllText($fileEsito).Trim() } else { "" }
        if ($esito -ne "OK") {
            $motivo = if ($esito -like "ERRORE|*") { $esito.Substring(7) } else { "si e' interrotto senza dire perche'" }
        }
    } catch {
        $motivo = $_.Exception.Message
        # 1223: alla richiesta di Windows si e' risposto No
        for ($e = $_.Exception; $e; $e = $e.InnerException) {
            if ($e -is [System.ComponentModel.Win32Exception] -and $e.NativeErrorCode -eq 1223) { $motivo = "alla richiesta di Windows si e' risposto No" }
        }
    }
    Remove-Item -Force $fileEsito -ErrorAction SilentlyContinue
    if ($motivo) {
        Scrivi "ERRORE: server non aggiornato: $motivo"
        Remove-Item -Recurse -Force $nuova -ErrorAction SilentlyContinue
        Riapri-Com-Era "Il server non e' stato aggiornato: $($motivo.TrimEnd('.')).`nI programmi sono rimasti quelli di prima e si puo' lavorare. Si puo' riprovare con lo stesso tasto."
        exit 1
    }
    Scrivi "Server aggiornato"
}

# 3. Scambio delle cartelle.
Mostra "Installo i programmi della versione $Versione. Non spegnere il computer."
try {
    if (Test-Path $precedente) { Remove-Item -Recurse -Force $precedente }
    Move-Item $Cartella $precedente
    Move-Item $appNuova $Cartella
    # Script di installazione della nuova versione accanto al programma.
    foreach ($f in "aggiorna.ps1", "disinstalla.ps1", "Disinstalla.bat", "ProvaRegistratore.bat", "esporta_trasloco.ps1", "pin_gestione.ps1") {
        $s = Join-Path $radiceNuova $f
        if (Test-Path $s) { Copy-Item -Force $s $Cartella }
    }
} catch {
    Scrivi "ERRORE nello scambio delle cartelle: $($_.Exception.Message). Ripristino."
    if (-not (Test-Path (Join-Path $Cartella $Programma)) -and (Test-Path $precedente)) {
        if (Test-Path $Cartella) { Remove-Item -Recurse -Force $Cartella }
        Move-Item $precedente $Cartella
    }
    Remove-Item -Recurse -Force $nuova -ErrorAction SilentlyContinue
    Riapri-Com-Era "Non si e' riusciti a sostituire i programmi. Resta la versione di prima."
    exit 1
}
Remove-Item -Recurse -Force $nuova -ErrorAction SilentlyContinue

# 4. Avvio della nuova versione: deve confermare entro $AttesaAvvio secondi.
Remove-Item -Force $conferma -ErrorAction SilentlyContinue
Mostra "Apro la versione nuova..."
$argomentiNuovi = ("$Argomenti --conferma-avvio").Trim()
$processo = Avvia $Cartella $argomentiNuovi
if ($finestra) { $finestra.TopMost = $false }
$ok = $false
for ($i = 0; $i -lt $AttesaAvvio; $i++) {
    Attendi 1000
    if (Test-Path $conferma) { $ok = $true; break }
    if ($processo.HasExited) { break }
}

if ($ok) {
    Remove-Item -Force $conferma -ErrorAction SilentlyContinue
    # Versione nuova anche in "App installate" di Windows (se l'installazione ve l'ha registrata)
    $chiaveApp = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\MondoDelRisparmio"   # ($registro e' il log)
    if ($Versione -and (Test-Path $chiaveApp)) {
        Set-ItemProperty -Path $chiaveApp -Name DisplayVersion -Value $Versione -ErrorAction SilentlyContinue
    }
    Scrivi "Aggiornamento $Versione installato. Versione precedente in $precedente"
    Lascia-Esito "OK" $(if ($conServer) { "Aggiornamento $Versione completato: server e programmi. Adesso si aggiornano anche le casse, alla prossima accensione." }
                        else { "Aggiornamento $Versione completato." })
    Chiudi-Finestra
    exit 0
}

# 5. La nuova versione non parte: si torna indietro.
Scrivi "ERRORE: la versione $Versione non si e' avviata. Ripristino della versione precedente."
if (-not $processo.HasExited) { Stop-Process -Id $processo.Id -Force -ErrorAction SilentlyContinue; Start-Sleep -Seconds 1 }
try {
    Remove-Item -Recurse -Force $Cartella
    Move-Item $precedente $Cartella
    if ($Versione) {
        $fallita = Join-Path $Dati "aggiornamenti\fallita.txt"
        New-Item -ItemType Directory -Force (Split-Path $fallita) | Out-Null
        Set-Content -Path $fallita -Value $Versione -Encoding ASCII
    }
    Riapri-Com-Era "La versione $Versione non si e' aperta: e' tornata quella di prima."
    Scrivi "Versione precedente ripristinata"
} catch {
    Scrivi "ERRORE GRAVE nel ripristino: $($_.Exception.Message). Reinstallare con Installa.bat"
}
exit 1
