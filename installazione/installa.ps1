# Installa (o aggiorna) cassa e gestione per l'utente corrente. Non servono permessi di amministratore.
# Si chiede subito che PC e' (Cassa, Ufficio con il server, Ufficio senza server, Tutti e due):
# i file copiati sono sempre gli stessi (programmi e librerie in comune, aggiornamento unico), il ruolo
# decide collegamenti, avvio automatico e server. Il ruolo si ricorda per la reinstallazione.
# I dati stanno in %LOCALAPPDATA%\Mondo del Risparmio\mdr-cassa e ...\mdr-gestione e non vengono
# toccati da installazione, aggiornamento o disinstallazione.
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param(
    [string]$Cartella = (Join-Path $env:LOCALAPPDATA "Programs\MondoDelRisparmio"),
    [switch]$NessunCollegamento,   # per le prove: niente desktop, menu Start, esecuzione automatica
    [switch]$AvvioAutomatico,
    [switch]$Silenzioso,           # nessuna domanda
    [switch]$Server,               # installa anche il server del negozio (senza chiederlo)
    [ValidateSet("", "Cassa", "Ufficio", "UfficioSenzaServer", "Tutti")]
    [string]$Ruolo = "",           # che PC e'; vuoto = si chiede (con -Silenzioso: Tutti, o Ufficio con -Server)
    [switch]$ConCassa,             # ruolo Ufficio: anche la cassa su questo PC (senza chiederlo)
    [switch]$SenzaServer           # il server lo installa chi chiama (programma di installazione grafico)
)

$ErrorActionPreference = "Stop"
$origine = Join-Path $PSScriptRoot "app"

function Errore([string]$testo) {
    Write-Host ""
    Write-Host "ERRORE: $testo" -ForegroundColor Red
    exit 1
}

Write-Host "Mondo del Risparmio (cassa e gestione) - installazione"
Write-Host ""

# Qt 6 richiede Windows 10 versione 1809 (build 17763) o successiva, a 64 bit.
$os = [Environment]::OSVersion.Version
if ($os.Major -lt 10 -or $os.Build -lt 17763) {
    Errore "serve Windows 10 versione 1809 o successiva (questo PC: build $($os.Build))."
}
if (-not [Environment]::Is64BitOperatingSystem) {
    Errore "serve Windows a 64 bit."
}
if (-not (Test-Path (Join-Path $origine "mdr-cassa.exe")) -or -not (Test-Path (Join-Path $origine "mdr-gestione.exe"))) {
    Errore "cartella 'app' non trovata accanto a Installa.bat: estrarre tutto lo zip prima di installare."
}
if (Get-Process mdr-cassa, mdr-gestione -ErrorAction SilentlyContinue) {
    Errore "cassa o gestione aperta: chiuderle (Impostazioni > Esci dal programma) e rilanciare l'installazione."
}

# Copia: sostituisce la versione precedente. Le versioni vecchie installavano solo la cassa in
# ...\MondoDelRisparmio\Cassa, che sta dentro questa cartella e viene tolta insieme.
$aggiornamento = (Test-Path (Join-Path $Cartella "mdr-cassa.exe")) -or (Test-Path (Join-Path $Cartella "Cassa\mdr-cassa.exe"))
if (Test-Path $Cartella) { Remove-Item -Recurse -Force $Cartella }
New-Item -ItemType Directory -Force $Cartella | Out-Null
Copy-Item -Recurse -Force (Join-Path $origine "*") $Cartella
Copy-Item -Force (Join-Path $PSScriptRoot "disinstalla.ps1"), (Join-Path $PSScriptRoot "Disinstalla.bat"), (Join-Path $PSScriptRoot "aggiorna.ps1"), (Join-Path $PSScriptRoot "esporta_trasloco.ps1"), (Join-Path $PSScriptRoot "pin_gestione.ps1") $Cartella
$provaRt = Join-Path $PSScriptRoot "ProvaRegistratore.bat"
if (Test-Path $provaRt) { Copy-Item -Force $provaRt $Cartella }
# Sblocco: i file estratti da uno zip scaricato hanno il "contrassegno del web" (Zone.Identifier)
# e Windows SmartScreen mostra "Autore sconosciuto" a ogni apertura. Gli exe non hanno la firma
# Authenticode: si toglie il contrassegno dai file installati. Non blocca l'installazione se fallisce.
try {
    Get-ChildItem $Cartella -Recurse -File | Unblock-File
    Write-Host "File sbloccati (niente avviso di Windows all'apertura)"
} catch {
    Write-Host "Avviso: sblocco dei file non riuscito ($($_.Exception.Message))" -ForegroundColor Yellow
}
$exe = Join-Path $Cartella "mdr-cassa.exe"
$exeGestione = Join-Path $Cartella "mdr-gestione.exe"
Write-Host "Programmi copiati in $Cartella"

# Ruolo di questo PC: quello della volta scorsa e' la risposta proposta.
$chiaveRuolo = "HKCU:\Software\MondoDelRisparmio"
$ruoloPrima = (Get-ItemProperty -Path $chiaveRuolo -Name Ruolo -ErrorAction SilentlyContinue).Ruolo
$ruoli = @("Cassa", "Ufficio", "UfficioSenzaServer", "Tutti")
if (-not $Ruolo) {
    if ($Server) {
        $Ruolo = "Ufficio"
    } elseif ($Silenzioso) {
        $Ruolo = if ($ruoloPrima -and $ruoli -contains $ruoloPrima) { $ruoloPrima } else { "Tutti" }
    } else {
        $proposta = [array]::IndexOf($ruoli, [string]$ruoloPrima) + 1
        Write-Host ""
        Write-Host "Che PC e' questo?"
        Write-Host "  1  CASSA                  solo la cassa (POS al banco)"
        Write-Host "  2  UFFICIO con il SERVER  gestione + server del negozio (uno solo nel negozio;"
        Write-Host "                            puo' essere anche una cassa: lo chiede dopo)"
        Write-Host "  3  UFFICIO senza server   solo la gestione; il server e' su un altro PC"
        Write-Host "  4  TUTTI E DUE            cassa e gestione, senza server"
        do {
            $testo = if ($proposta -gt 0) { "Scelta (1-4, Invio = $proposta)" } else { "Scelta (1-4)" }
            $risposta = (Read-Host $testo).Trim()
            if (-not $risposta -and $proposta -gt 0) { $risposta = "$proposta" }
        } until ($risposta -match '^[1-4]$')
        $Ruolo = $ruoli[[int]$risposta - 1]
    }
}
# PowerShell non distingue le maiuscole: $conCassa E' il parametro -ConCassa, si legge prima di riscriverlo
$cassaChiesta = [bool]$ConCassa
$conCassa = $Ruolo -eq "Cassa" -or $Ruolo -eq "Tutti"
$conGestione = $Ruolo -ne "Cassa"
if ($Ruolo -eq "Ufficio") {
    $Server = $true
    # Anche una cassa (Windows 10/11) puo' fare da server, es. finche' l'ufficio ha un PC vecchio.
    $cassaPrima = (Get-ItemProperty -Path $chiaveRuolo -Name ServerConCassa -ErrorAction SilentlyContinue).ServerConCassa
    if ($cassaChiesta -or $Silenzioso) {
        $conCassa = $cassaChiesta -or $cassaPrima -eq 1
    } else {
        $risposta = Read-Host "Su questo PC si vende anche (installare la cassa)? (S/N)"
        $conCassa = $risposta -match '^[sS]'
    }
}
Write-Host "Questo PC: $Ruolo"

function Collegamento([string]$percorso, [string]$destinazione, [string]$argomenti, [string]$descrizione) {
    $shell = New-Object -ComObject WScript.Shell
    $l = $shell.CreateShortcut($percorso)
    $l.TargetPath = $destinazione
    $l.Arguments = $argomenti
    $l.WorkingDirectory = $Cartella
    $l.Description = $descrizione
    $l.IconLocation = "$destinazione,0"
    $l.Save()
}

if (-not $NessunCollegamento) {
    # In "App installate" di Windows (Impostazioni > App), per l'utente: senza permessi di amministratore
    $registro = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\MondoDelRisparmio"
    $fileVersione = Join-Path $Cartella "versione.txt"
    $versioneInstallata = if (Test-Path $fileVersione) { (Get-Content $fileVersione -TotalCount 1).Trim() } else { "" }
    New-Item -Path $registro -Force | Out-Null
    Set-ItemProperty -Path $registro -Name DisplayName -Value "Mondo del Risparmio (cassa e gestione)"
    Set-ItemProperty -Path $registro -Name DisplayVersion -Value $versioneInstallata
    Set-ItemProperty -Path $registro -Name Publisher -Value "Mondo del Risparmio"
    Set-ItemProperty -Path $registro -Name DisplayIcon -Value "$exe,0"
    Set-ItemProperty -Path $registro -Name InstallLocation -Value $Cartella
    Set-ItemProperty -Path $registro -Name UninstallString -Value ('"' + (Join-Path $Cartella "Disinstalla.bat") + '"')
    Set-ItemProperty -Path $registro -Name NoModify -Value 1 -Type DWord
    Set-ItemProperty -Path $registro -Name NoRepair -Value 1 -Type DWord
    $kb = [int]((Get-ChildItem $Cartella -Recurse -File | Measure-Object Length -Sum).Sum / 1KB)
    Set-ItemProperty -Path $registro -Name EstimatedSize -Value $kb -Type DWord
    Write-Host "Registrato in App installate di Windows"

    New-Item -Path $chiaveRuolo -Force | Out-Null
    Set-ItemProperty -Path $chiaveRuolo -Name Ruolo -Value $Ruolo
    Set-ItemProperty -Path $chiaveRuolo -Name ServerConCassa -Value ([int]($Ruolo -eq "Ufficio" -and $conCassa)) -Type DWord

    # Collegamenti solo dei programmi di questo ruolo (quelli dell'altro, se c'erano, si tolgono)
    $desktop = [Environment]::GetFolderPath("Desktop")
    $lnkCassa = Join-Path $desktop "Cassa Mondo del Risparmio.lnk"
    $lnkGestione = Join-Path $desktop "Gestione Mondo del Risparmio.lnk"
    if ($conCassa) { Collegamento $lnkCassa $exe "--schermo-intero" "Cassa a schermo intero" }
    elseif (Test-Path $lnkCassa) { Remove-Item -Force $lnkCassa }
    if ($conGestione) { Collegamento $lnkGestione $exeGestione "" "Anagrafiche e amministrazione" }
    elseif (Test-Path $lnkGestione) { Remove-Item -Force $lnkGestione }

    $menu = Join-Path ([Environment]::GetFolderPath("Programs")) "Mondo del Risparmio"
    if (Test-Path $menu) { Remove-Item -Recurse -Force $menu }   # toglie anche i collegamenti delle versioni vecchie
    New-Item -ItemType Directory -Force $menu | Out-Null
    if ($conCassa) {
        Collegamento (Join-Path $menu "Cassa.lnk") $exe "--schermo-intero" "Cassa a schermo intero"
        Collegamento (Join-Path $menu "Cassa (in finestra).lnk") $exe "" "Cassa in una finestra"
    }
    if ($conGestione) { Collegamento (Join-Path $menu "Gestione.lnk") $exeGestione "" "Anagrafiche e amministrazione" }
    if ($Ruolo -eq "Ufficio") {
        # Trasloco del server su un PC nuovo: passo 1, sul PC vecchio (chiede i permessi da solo)
        $l = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path $menu "Trasloco - esporta il server.lnk"))
        $l.TargetPath = "powershell.exe"
        $l.Arguments = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$(Join-Path $Cartella 'esporta_trasloco.ps1')`""
        $l.WorkingDirectory = $Cartella
        $l.Description = "Salva dati e chiavi del server su una chiavetta, per spostarlo su un altro PC"
        $l.Save()
        # PIN dimenticato: solo sul PC del server, con i permessi di amministratore di Windows
        $l = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path $menu "PIN della gestione.lnk"))
        $l.TargetPath = "powershell.exe"
        $l.Arguments = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$(Join-Path $Cartella 'pin_gestione.ps1')`""
        $l.WorkingDirectory = $Cartella
        $l.Description = "Sceglie un PIN nuovo per entrare nella gestione (PIN dimenticato)"
        $l.Save()
    }
    Collegamento (Join-Path $menu "Disinstalla.lnk") (Join-Path $Cartella "Disinstalla.bat") "" "Rimuove cassa e gestione (i dati restano)"
    Write-Host "Collegamenti creati sul desktop e nel menu Start"

    if (-not $conCassa) {
        $AvvioAutomatico = $false
    } elseif ($Ruolo -eq "Cassa" -and -not $Silenzioso) {
        $AvvioAutomatico = $true    # il POS apre la cassa all'accensione
    } elseif (-not $Silenzioso -and -not $AvvioAutomatico) {
        $risposta = Read-Host "Avviare la cassa automaticamente all'accensione del PC? (S sul POS, N sul PC ufficio)"
        $AvvioAutomatico = $risposta -match '^[sS]'
    }
    $esecuzione = Join-Path ([Environment]::GetFolderPath("Startup")) "Cassa Mondo del Risparmio.lnk"
    if ($AvvioAutomatico) {
        Collegamento $esecuzione $exe "--schermo-intero" "Cassa a schermo intero"
        Write-Host "Avvio automatico attivato"
    } elseif (Test-Path $esecuzione) {
        Remove-Item -Force $esecuzione
    }
    # PC del server: all'accensione si apre la gestione, gia' sulla schermata con nome e PIN
    $esecuzioneGestione = Join-Path ([Environment]::GetFolderPath("Startup")) "Gestione Mondo del Risparmio.lnk"
    if ($Ruolo -eq "Ufficio") {
        Collegamento $esecuzioneGestione $exeGestione "" "Anagrafiche e amministrazione"
        Write-Host "La gestione si apre da sola all'accensione del PC"
    } elseif (Test-Path $esecuzioneGestione) {
        Remove-Item -Force $esecuzioneGestione
    }
}

# Server del negozio su questo PC: si chiede solo se nel pacchetto c'e' la cartella "server".
# Va in una finestra da amministratore a parte (server_negozio.ps1); cassa e gestione no.
$scriptServer = Join-Path $PSScriptRoot "server_negozio.ps1"
$giaServer = [bool](Get-ScheduledTask -TaskName "MDR Server" -ErrorAction SilentlyContinue)
if ($Server -and -not $SenzaServer -and -not (Test-Path (Join-Path $PSScriptRoot "server"))) {
    Write-Host "ATTENZIONE: in questo pacchetto manca la cartella 'server': il server non si installa." -ForegroundColor Yellow
}
if (-not $SenzaServer -and (Test-Path $scriptServer) -and (Test-Path (Join-Path $PSScriptRoot "server")) -and ($Server -or $giaServer)) {
    # Si chiede solo se il server c'e' gia' (aggiornarlo?); con il ruolo "Ufficio" si installa e basta.
    if (-not $Server -and -not $Silenzioso) {
        Write-Host ""
        $risposta = Read-Host "Su questo PC c'e' il server del negozio. Aggiornarlo? (S/N)"
        $Server = $risposta -match '^[sS]'
    }
    if ($Server) {
        Write-Host "Installazione del server: Windows chiede i permessi di amministratore..."
        try {
            $p = Start-Process powershell -Verb RunAs -Wait -PassThru -ArgumentList @(
                "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$scriptServer`"")
            if ($p.ExitCode -eq 0) {
                Write-Host "Server del negozio installato: parte all'accensione e quando si apre la gestione." -ForegroundColor Green
            } else {
                Write-Host "ATTENZIONE: installazione del server non riuscita (vedere la finestra del server). Rilanciare Installa.bat." -ForegroundColor Yellow
            }
        } catch {
            Write-Host "ATTENZIONE: server non installato (permessi di amministratore negati)." -ForegroundColor Yellow
        }
    }
}

Write-Host ""
if ($aggiornamento) {
    Write-Host "Aggiornamento completato. Vendite e impostazioni sono state mantenute." -ForegroundColor Green
} else {
    Write-Host "Installazione completata." -ForegroundColor Green
}

if (-not $Silenzioso) {
    if ($conCassa) {
        $risposta = Read-Host "Avviare la cassa adesso? (S/N)"
        if ($risposta -match '^[sS]') { Start-Process $exe -ArgumentList "--schermo-intero" -WorkingDirectory $Cartella }
    } else {
        $risposta = Read-Host "Avviare la gestione adesso? (S/N)"
        if ($risposta -match '^[sS]') { Start-Process $exeGestione -WorkingDirectory $Cartella }
    }
}
