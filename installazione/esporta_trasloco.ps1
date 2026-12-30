# Trasloco del server, passo 1 con le finestre (menu Start > Mondo del Risparmio > "Trasloco -
# esporta il server", solo sul PC del server): chiede i permessi, fa scegliere dove salvare
# (la chiavetta) e lancia esporta_server.ps1. Passo 2 sul PC nuovo: il programma di installazione,
# ruolo "Ufficio con il server", "Trasloco da un altro PC".
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param([string]$Server = "C:\MondoDelRisparmio\server")

$ErrorActionPreference = "Continue"
Add-Type -AssemblyName System.Windows.Forms
[System.Windows.Forms.Application]::EnableVisualStyles()
$titolo = "Trasloco del server"

function Messaggio([string]$Testo, [string]$Icona = "Information") {
    [System.Windows.Forms.MessageBox]::Show($Testo, $titolo, "OK", $Icona) | Out-Null
}

# La password di PostgreSQL e' leggibile solo dagli amministratori: si riparte chiedendo i permessi
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    try {
        Start-Process powershell -Verb RunAs -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-WindowStyle", "Hidden",
            "-File", "`"$PSCommandPath`"", "-Server", "`"$Server`"")
    } catch {
        Messaggio "Servono i permessi di amministratore per esportare il server." "Warning"
    }
    exit
}

$script = Join-Path $Server "script\esporta_server.ps1"
if (-not (Test-Path $script)) {
    Messaggio "Su questo PC non c'e' il server del negozio ($Server)." "Warning"
    exit 1
}

$risposta = [System.Windows.Forms.MessageBox]::Show(
    "Si salvano su una chiavetta (o un disco esterno) tutti i dati del negozio e le chiavi del server, " +
    "per spostare il server su un altro PC.`r`n`r`n" +
    "Prima di continuare: fare la chiusura Z sulle casse e non vendere durante l'esportazione " +
    "(qualche minuto). Le vendite fatte dopo restano nelle casse e arrivano al server nuovo.`r`n`r`n" +
    "Continuare e scegliere dove salvare?", $titolo, "OKCancel", "Information")
if ($risposta -ne "OK") { exit }

$scelta = New-Object System.Windows.Forms.FolderBrowserDialog
$scelta.Description = "Dove salvare il trasloco (es. la chiavetta USB)"
$scelta.ShowNewFolderButton = $true
if ($scelta.ShowDialog() -ne "OK") { exit }

# Finestra "attendere" mentre lavora (l'esportazione gira in un processo a parte)
$attesa = New-Object System.Windows.Forms.Form
$attesa.Text = $titolo
$attesa.Width = 420; $attesa.Height = 130
$attesa.StartPosition = "CenterScreen"
$attesa.FormBorderStyle = "FixedDialog"; $attesa.ControlBox = $false
$etichetta = New-Object System.Windows.Forms.Label
$etichetta.Text = "Esportazione in corso, attendere..."
$etichetta.AutoSize = $false; $etichetta.Dock = "Fill"; $etichetta.TextAlign = "MiddleCenter"
$attesa.Controls.Add($etichetta)
$attesa.Show(); $attesa.Refresh()

$registro = Join-Path $env:TEMP "mdr_esporta_trasloco.log"
$p = Start-Process powershell -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$script`"",
    "-Cartella", "`"$Server`"", "-Destinazione", "`"$($scelta.SelectedPath)`"") `
    -WindowStyle Hidden -PassThru -RedirectStandardOutput $registro -RedirectStandardError "$registro.err"
while (-not $p.HasExited) { [System.Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 200 }
$attesa.Close()

$uscita = Get-Content $registro -ErrorAction SilentlyContinue
if ($p.ExitCode -eq 0) {
    $cartella = $uscita | Select-Object -Last 1
    Messaggio ("Esportazione riuscita:`r`n$cartella`r`n`r`n" +
        "Sul PC nuovo: programma di installazione, ruolo 'Ufficio con il server', poi 'Trasloco da un altro PC' " +
        "e scegliere questa cartella.`r`n`r`n" +
        "ATTENZIONE: contiene i dati del negozio e le chiavi del server. Tenere la chiavetta al sicuro e " +
        "cancellare la cartella a trasloco finito.")
} else {
    $errore = ((Get-Content "$registro.err" -ErrorAction SilentlyContinue) + $uscita | Where-Object { $_ } | Select-Object -Last 6) -join "`r`n"
    Messaggio "Esportazione NON riuscita:`r`n`r`n$errore`r`n`r`nRegistro: $registro" "Error"
}
