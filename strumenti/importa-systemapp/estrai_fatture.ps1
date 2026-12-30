# Estrae le fatture elettroniche di SystemApp (database MDR_Fatt_Elett) in file XML/P7M, da
# caricare poi in mdr-gestione: scheda Fatture, "Archivio storico...", "Carica fatture...",
# fonte "SystemApp", scegliendo la cartella di uscita.
#
#   .\estrai_fatture.ps1
#   .\estrai_fatture.ps1 -Uscita C:\import\fatture
#
# Non serve conoscere le tabelle di SystemApp: lo script cerca in tutte le colonne di testo e
# binarie del database quelle che contengono una FatturaPA e salva ogni valore in un file.
# Se non trova niente, elenca tabelle e colonne grandi: mandare l'elenco per adattarlo.
# Prima: SQL Server LocalDB con MDR_Fatt_Elett collegato da una COPIA dei file (vedi
# docs/MIGRAZIONE_SYSTEMAPP.md). I file contengono dati reali: restano fuori dal repository.
# (file in solo ASCII: PowerShell 5.1 legge i .ps1 senza BOM come ANSI)
param(
    [string]$Server = "(localdb)\SystemApp",
    [string]$Database = "MDR_Fatt_Elett",
    [string]$Uscita = ""
)

$ErrorActionPreference = "Continue"
if (-not $Uscita) {
    $Uscita = Join-Path $env:LOCALAPPDATA ("Mondo del Risparmio\fatture-systemapp\" + (Get-Date -Format "yyyyMMdd-HHmm"))
}
New-Item -ItemType Directory -Force $Uscita | Out-Null

try {
    $conn = New-Object System.Data.SqlClient.SqlConnection "Server=$Server;Database=$Database;Integrated Security=true;Connection Timeout=60"
    $conn.Open()
} catch {
    Write-Host "Database $Database non raggiungibile su ${Server}: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "Collegare prima la copia di MDR_Fatt_Elett a LocalDB (docs/MIGRAZIONE_SYSTEMAPP.md)."
    exit 1
}

function Query([string]$sql) {
    $cmd = $conn.CreateCommand()
    $cmd.CommandTimeout = 900
    $cmd.CommandText = $sql
    # La virgola serve: senza, PowerShell scorre il lettore e restituisce le righe al suo posto
    return ,$cmd.ExecuteReader()
}

$utf8Bom = New-Object System.Text.UTF8Encoding $true

# Colonne che possono contenere un XML o un file firmato
$colonne = @()
$r = Query @"
SELECT c.TABLE_SCHEMA, c.TABLE_NAME, c.COLUMN_NAME, c.DATA_TYPE
  FROM INFORMATION_SCHEMA.COLUMNS c
  JOIN INFORMATION_SCHEMA.TABLES t ON t.TABLE_SCHEMA = c.TABLE_SCHEMA AND t.TABLE_NAME = c.TABLE_NAME
 WHERE t.TABLE_TYPE = 'BASE TABLE'
   AND (c.DATA_TYPE IN ('xml', 'text', 'ntext', 'image')
        OR (c.DATA_TYPE IN ('varchar', 'nvarchar', 'varbinary') AND c.CHARACTER_MAXIMUM_LENGTH = -1))
 ORDER BY c.TABLE_NAME, c.ORDINAL_POSITION
"@
while ($r.Read()) {
    $colonne += [pscustomobject]@{ Schema = $r.GetString(0); Tabella = $r.GetString(1); Colonna = $r.GetString(2); Tipo = $r.GetString(3) }
}
$r.Close()
Write-Host "Estrazione da $Server/$Database in $Uscita"
Write-Host ("Colonne da controllare: {0}" -f $colonne.Count)

$totale = 0
foreach ($c in $colonne) {
    $nome = "[" + $c.Schema + "].[" + $c.Tabella + "]"
    $col = "[" + $c.Colonna + "]"
    $binaria = $c.Tipo -eq "varbinary" -or $c.Tipo -eq "image"
    if ($binaria) {
        $sql = "SELECT $col FROM $nome WHERE $col IS NOT NULL"
    } else {
        $sql = "SELECT CAST($col AS nvarchar(max)) FROM $nome WHERE CAST($col AS nvarchar(max)) LIKE '%FatturaElettronica%'"
    }
    try { $r = Query $sql } catch { Write-Host "  $nome.$col saltata: $($_.Exception.Message)"; continue }
    $n = 0
    while ($r.Read()) {
        if ($r.IsDBNull(0)) { continue }
        $base = Join-Path $Uscita ("{0}_{1}_{2:D6}" -f $c.Tabella, $c.Colonna, ($n + 1))
        if ($binaria) {
            [byte[]]$dati = $r.GetValue(0)
            $ascii = [System.Text.Encoding]::ASCII.GetString($dati)
            if ($ascii -notmatch "FatturaElettronica") { continue }
            # XML in chiaro o file firmato (p7m: comincia con una SEQUENCE ASN.1, byte 0x30)
            if ($dati.Length -gt 0 -and $dati[0] -eq 0x30) {
                [System.IO.File]::WriteAllBytes("$base.xml.p7m", $dati)
            } else {
                [System.IO.File]::WriteAllBytes("$base.xml", $dati)
            }
        } else {
            $testo = $r.GetString(0)
            # Testo gia' decodificato da SQL Server: si toglie la dichiarazione e si salva in UTF-8 con BOM
            $testo = [regex]::Replace($testo, '^\s*<\?xml[^>]*\?>', '')
            [System.IO.File]::WriteAllText("$base.xml", $testo, $utf8Bom)
        }
        $n++
    }
    $r.Close()
    if ($n -gt 0) {
        Write-Host ("  {0,-50} {1,6} file" -f "$($c.Tabella).$($c.Colonna)", $n)
        $totale += $n
    }
}

if ($totale -eq 0) {
    Write-Host "Nessuna fattura trovata. Tabelle e colonne grandi del database:" -ForegroundColor Yellow
    foreach ($c in $colonne) { Write-Host ("  {0}.{1} ({2})" -f $c.Tabella, $c.Colonna, $c.Tipo) }
    $r = Query "SELECT t.name, SUM(p.rows) FROM sys.tables t JOIN sys.partitions p ON p.object_id = t.object_id AND p.index_id IN (0,1) GROUP BY t.name ORDER BY t.name"
    while ($r.Read()) { Write-Host ("  {0,-40} {1,8} righe" -f $r.GetString(0), $r.GetValue(1)) }
    $r.Close()
    # Installazioni che nel database tengono solo gli elenchi: i file sono in cartelle del PC di SystemApp
    $r = Query "SELECT RTRIM(cartella_file_XML_OUT), RTRIM(cartella_BK_file_XML_IN), RTRIM(cartella_file_XML_IN) FROM Parametri_Base"
    if ($r -and $r.Read()) {
        Write-Host "Le fatture sono file in queste cartelle del PC di SystemApp (copiarle e caricarle dalla gestione):" -ForegroundColor Yellow
        for ($i = 0; $i -lt $r.FieldCount; $i++) { Write-Host ("  " + $r.GetValue($i)) }
        $r.Close()
    }
} else {
    Write-Host ("Totale: {0} file in {1}" -f $totale, $Uscita) -ForegroundColor Green
    Write-Host "Ora in mdr-gestione: Fatture, Archivio storico..., Carica fatture..., SystemApp, e scegliere questa cartella."
    Write-Host "Le fatture gia' presenti (anche da Aruba) non si duplicano."
}
$conn.Close()
