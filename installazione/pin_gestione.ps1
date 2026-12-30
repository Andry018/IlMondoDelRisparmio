# PIN per entrare nella gestione, scelto dal PC del server (menu Start > Mondo del Risparmio > "PIN
# della gestione"): quando l'amministratore l'ha dimenticato, o non l'ha mai avuto (server
# installati fino alla 0.4.5, dove si entrava con la password). Chiede i permessi di
# amministratore di Windows: chi non li ha non puo' cambiare il PIN da qui.
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param([string]$Server = "C:\MondoDelRisparmio\server")

$ErrorActionPreference = "Continue"
Add-Type -AssemblyName System.Windows.Forms
[System.Windows.Forms.Application]::EnableVisualStyles()
$titolo = "PIN della gestione"

function Messaggio([string]$Testo, [string]$Icona = "Information") {
    [System.Windows.Forms.MessageBox]::Show($Testo, $titolo, "OK", $Icona) | Out-Null
}

# La password di PostgreSQL e' leggibile solo dagli amministratori: si riparte chiedendo i permessi
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    try {
        Start-Process powershell -Verb RunAs -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-WindowStyle", "Hidden",
            "-File", "`"$PSCommandPath`"", "-Server", "`"$Server`"") -ErrorAction Stop
    } catch {
        Messaggio "Servono i permessi di amministratore di Windows per cambiare il PIN." "Warning"
    }
    exit
}
$comune = Join-Path $Server "script\comune.ps1"
if (-not (Test-Path $comune)) {
    Messaggio "Su questo PC non c'e' il server del negozio ($Server)." "Warning"
    exit 1
}
. $comune

$f = New-Object System.Windows.Forms.Form
$f.Text = $titolo
$f.ClientSize = New-Object System.Drawing.Size(380, 235)
$f.StartPosition = "CenterScreen"
$f.FormBorderStyle = "FixedDialog"; $f.MaximizeBox = $false; $f.MinimizeBox = $false
$f.TopMost = $true

function Riga([string]$Testo, [int]$Y, [bool]$Nascosto) {
    $e = New-Object System.Windows.Forms.Label
    $e.Text = $Testo; $e.Left = 20; $e.Top = $Y + 3; $e.Width = 110
    $c = New-Object System.Windows.Forms.TextBox
    $c.Left = 135; $c.Top = $Y; $c.Width = 220
    if ($Nascosto) { $c.UseSystemPasswordChar = $true; $c.MaxLength = 8 }
    $f.Controls.Add($e); $f.Controls.Add($c)
    return $c
}
$spiega = New-Object System.Windows.Forms.Label
$spiega.Text = "PIN nuovo per entrare nella gestione, da 4 a 8 cifre. Se l'amministratore e' uno solo, il nome si puo' lasciare vuoto."
$spiega.Left = 20; $spiega.Top = 15; $spiega.Width = 340; $spiega.Height = 35
$f.Controls.Add($spiega)
$nome = Riga "Nome" 60 $false
$pin = Riga "PIN nuovo" 95 $true
$ancora = Riga "Ripetere il PIN" 130 $true
$salva = New-Object System.Windows.Forms.Button
$salva.Text = "Salva"; $salva.Left = 165; $salva.Top = 180; $salva.Width = 90; $salva.Height = 32
$annulla = New-Object System.Windows.Forms.Button
$annulla.Text = "Annulla"; $annulla.Left = 265; $annulla.Top = 180; $annulla.Width = 90; $annulla.Height = 32
$annulla.DialogResult = "Cancel"
$f.Controls.Add($salva); $f.Controls.Add($annulla)
$f.AcceptButton = $salva; $f.CancelButton = $annulla

$salva.Add_Click({
    if ($pin.Text -notmatch '^[0-9]{4,8}$') { Messaggio "Il PIN deve avere da 4 a 8 cifre (solo numeri)." "Warning"; return }
    if ($pin.Text -ne $ancora.Text) { Messaggio "I due PIN non sono uguali." "Warning"; return }
    # In un file e non sulla riga di comando: il PIN si leggerebbe nell'elenco dei processi
    $temp = [System.IO.Path]::GetTempFileName()
    try {
        $conf = Leggi-Configurazione $Server
        Scrivi-Testo $temp ("select accesso.reimposta_pin({0}, {1});" -f (Sql-Testo $nome.Text), (Sql-Testo $pin.Text))
        Esegui-FileSql $conf $temp
        Messaggio "PIN cambiato: adesso si entra nella gestione con il nome e il PIN nuovo."
        $f.Close()
    } catch {
        $errore = ("$_" -replace '(?s).*(ERROR|ERRORE):\s*', '') -replace '(?s)\s*(CONTEXT|CONTESTO).*', ''
        Messaggio "PIN NON cambiato: $errore" "Error"
    } finally {
        Remove-Item $temp -Force -ErrorAction SilentlyContinue
    }
})
$f.ShowDialog() | Out-Null
