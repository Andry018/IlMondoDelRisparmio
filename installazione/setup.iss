; Programma di installazione con le finestre (Inno Setup 6): MondoDelRisparmio-Setup-<versione>.exe
; E' solo la "faccia" grafica: copia il pacchetto in una cartella temporanea e lancia gli stessi
; script dello zip (installa.ps1 per cassa e gestione, server_negozio.ps1 per il server), cosi'
; l'installazione resta una sola. La disinstallazione e' quella di installa.ps1 (App installate).
; Lo compila scripts\crea_pacchetto.ps1:
;   ISCC.exe /DVersione=0.4.3 /DPacchetto=<cartella del pacchetto> /O<uscita> installazione\setup.iss

#ifndef Versione
  #define Versione "0.0.0"
#endif
#ifndef Pacchetto
  #define Pacchetto "..\dist\MondoDelRisparmio-" + Versione
#endif

[Setup]
AppId={{6F1D2B7E-4C2A-4E43-9A5D-3B8E2A1C7D10}
AppName=Mondo del Risparmio
AppVersion={#Versione}
AppVerName=Mondo del Risparmio {#Versione}
AppPublisher=Mondo del Risparmio
VersionInfoVersion={#Versione}
OutputBaseFilename=MondoDelRisparmio-Setup-{#Versione}
; Per l'utente, senza permessi: i permessi di amministratore li chiede solo la parte del server
PrivilegesRequired=lowest
CreateAppDir=no
DisableProgramGroupPage=yes
DisableReadyPage=no
Uninstallable=no
CreateUninstallRegKey=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Qt 6: Windows 10 versione 1809 o successiva
MinVersion=10.0.17763
WizardStyle=modern
SetupIconFile=..\src\cassa\risorse\icona.ico
Compression=lzma2/max
SolidCompression=yes

[Languages]
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Messages]
it.WelcomeLabel2=Installa la cassa e la gestione di Mondo del Risparmio su questo PC e, se serve, il server del negozio.%n%nChiudere cassa e gestione prima di continuare.

[Files]
Source: "{#Pacchetto}\*"; DestDir: "{tmp}\pacchetto"; Flags: recursesubdirs ignoreversion

[Run]
Filename: "{localappdata}\Programs\MondoDelRisparmio\mdr-cassa.exe"; Parameters: "--schermo-intero"; Description: "Avvia la cassa"; Flags: postinstall nowait skipifsilent; Check: ConCassa
Filename: "{localappdata}\Programs\MondoDelRisparmio\mdr-gestione.exe"; Description: "Avvia la gestione"; Flags: postinstall nowait skipifsilent unchecked; Check: ConGestione

[Code]
const
  CartellaServer = 'C:\MondoDelRisparmio\server';

var
  PaginaRuolo: TInputOptionWizardPage;      // Cassa / Ufficio con server / Ufficio senza / Tutti
  PaginaServer: TInputOptionWizardPage;     // server nuovo / trasloco
  PaginaAccount: TInputQueryWizardPage;     // primo amministratore: nome e PIN
  PaginaTrasloco: TInputDirWizardPage;      // cartella MDR-trasloco-...
  PaginaOpzioni: TInputOptionWizardPage;    // anche la cassa, rete privata
  PaginaAvvio: TInputOptionWizardPage;      // Tutti e due: cassa all'accensione
  PaginaBackup: TInputDirWizardPage;        // seconda copia dei backup (facoltativa)
  GiaServer: Boolean;

function Ruolo: String;
begin
  case PaginaRuolo.SelectedValueIndex of
    0: Result := 'Cassa';
    1: Result := 'Ufficio';
    2: Result := 'UfficioSenzaServer';
  else
    Result := 'Tutti';
  end;
end;

function ConServer: Boolean;
begin
  Result := PaginaRuolo.SelectedValueIndex = 1;
end;

function ServerNuovo: Boolean;
begin
  Result := ConServer and not GiaServer;
end;

function Trasloco: Boolean;
begin
  Result := ServerNuovo and (PaginaServer.SelectedValueIndex = 1);
end;

function ConCassa: Boolean;
begin
  Result := (Ruolo = 'Cassa') or (Ruolo = 'Tutti') or (ConServer and PaginaOpzioni.Values[0]);
end;

function ConGestione: Boolean;
begin
  Result := Ruolo <> 'Cassa';
end;

procedure InitializeWizard;
var
  Prima: String;
  ConCassaPrima: Cardinal;
begin
  // Il server c'e' gia' se c'e' la sua cartella degli script (config\ e' solo per amministratori)
  GiaServer := DirExists(CartellaServer + '\script');

  PaginaRuolo := CreateInputOptionPage(wpWelcome, 'Che PC è questo?',
    'Si installano solo i programmi che servono su questo PC.',
    'Il server del negozio va su UN SOLO PC, acceso durante l''orario di apertura.', True, False);
  PaginaRuolo.Add('CASSA - solo la cassa (POS al banco), parte all''accensione del PC');
  PaginaRuolo.Add('UFFICIO con il SERVER - gestione e server del negozio (anche su una cassa)');
  PaginaRuolo.Add('UFFICIO senza server - solo la gestione, il server è su un altro PC');
  PaginaRuolo.Add('TUTTI E DUE - cassa e gestione, senza server');
  // Proposta: la scelta della volta prima, oppure Ufficio se qui c'e' gia' il server
  if not RegQueryStringValue(HKCU, 'Software\MondoDelRisparmio', 'Ruolo', Prima) then Prima := '';
  if Prima = 'Cassa' then PaginaRuolo.SelectedValueIndex := 0
  else if (Prima = 'Ufficio') or GiaServer then PaginaRuolo.SelectedValueIndex := 1
  else if Prima = 'UfficioSenzaServer' then PaginaRuolo.SelectedValueIndex := 2
  else if Prima = 'Tutti' then PaginaRuolo.SelectedValueIndex := 3
  else PaginaRuolo.SelectedValueIndex := 0;

  PaginaServer := CreateInputOptionPage(PaginaRuolo.ID, 'Server del negozio',
    'Il server è nuovo o arriva da un altro PC?',
    'Per il trasloco, sul PC vecchio si usa prima "Trasloco - esporta il server" (menu Start > Mondo del Risparmio).',
    True, False);
  PaginaServer.Add('Server nuovo (prima installazione del negozio)');
  PaginaServer.Add('Trasloco da un altro PC: ho la cartella MDR-trasloco sulla chiavetta');
  PaginaServer.SelectedValueIndex := 0;

  PaginaAccount := CreateInputQueryPage(PaginaServer.ID, 'Primo amministratore',
    'Con questo utente si entra nella gestione e si creano gli altri.',
    'Nome: come comparirà nel programma (es. Mario). PIN: da 4 a 8 cifre, si scrive a ogni apertura della gestione.');
  PaginaAccount.Add('Nome:', False);
  PaginaAccount.Add('PIN:', True);
  PaginaAccount.Add('Ripetere il PIN:', True);

  PaginaTrasloco := CreateInputDirPage(PaginaAccount.ID, 'Trasloco da un altro PC',
    'Scegliere la cartella MDR-trasloco-... creata sul PC vecchio.',
    'Dati, utenti e chiavi del server vecchio passano su questo PC: le casse lo ritrovano da sole.', False, '');
  PaginaTrasloco.Add('Cartella del trasloco:');

  PaginaOpzioni := CreateInputOptionPage(PaginaTrasloco.ID, 'Opzioni del server', '', '', False, False);
  PaginaOpzioni.Add('Su questo PC si vende anche (installare la cassa)');
  PaginaOpzioni.Add('Se la rete è "Pubblica", impostarla come "Privata" (altrimenti le casse non vedono il server)');
  PaginaOpzioni.Values[1] := True;
  if RegQueryDWordValue(HKCU, 'Software\MondoDelRisparmio', 'ServerConCassa', ConCassaPrima) then
    PaginaOpzioni.Values[0] := ConCassaPrima = 1;

  PaginaBackup := CreateInputDirPage(PaginaOpzioni.ID, 'Seconda copia dei backup',
    'Fortemente consigliata: un disco esterno o una cartella di rete (NAS).',
    'Il server fa un backup all''accensione e ogni 4 ore. Lasciare vuoto se non c''è un secondo disco.', False, '');
  PaginaBackup.Add('Cartella:');

  PaginaAvvio := CreateInputOptionPage(PaginaBackup.ID, 'Avvio della cassa', '', '', False, False);
  PaginaAvvio.Add('Avviare la cassa automaticamente all''accensione del PC');
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if PageID = PaginaServer.ID then Result := not ServerNuovo
  else if PageID = PaginaAccount.ID then Result := not ServerNuovo or Trasloco
  else if PageID = PaginaTrasloco.ID then Result := not Trasloco
  else if PageID = PaginaOpzioni.ID then Result := not ConServer
  else if PageID = PaginaBackup.ID then Result := not ServerNuovo
  else if PageID = PaginaAvvio.ID then Result := Ruolo <> 'Tutti';
end;

function PinValido(Pin: String): Boolean;
var
  I: Integer;
begin
  Result := (Length(Pin) >= 4) and (Length(Pin) <= 8);
  for I := 1 to Length(Pin) do
    if (Pin[I] < '0') or (Pin[I] > '9') then Result := False;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Nome: String;
begin
  Result := True;
  if CurPageID = PaginaAccount.ID then begin
    Nome := Trim(PaginaAccount.Values[0]);
    if (Nome = '') or (Pos('"', Nome) > 0) or (Pos('@', Nome) > 0) then begin
      MsgBox('Scrivere il nome, es. Mario.', mbError, MB_OK);
      Result := False;
    end else if not PinValido(PaginaAccount.Values[1]) then begin
      MsgBox('Il PIN deve avere da 4 a 8 cifre (solo numeri).', mbError, MB_OK);
      Result := False;
    end else if PaginaAccount.Values[1] <> PaginaAccount.Values[2] then begin
      MsgBox('I due PIN non sono uguali.', mbError, MB_OK);
      Result := False;
    end;
  end else if CurPageID = PaginaTrasloco.ID then begin
    if not FileExists(AddBackslash(PaginaTrasloco.Values[0]) + 'database.dump') then begin
      MsgBox('In questa cartella non c''è database.dump: scegliere la cartella MDR-trasloco-... creata sul PC vecchio.', mbError, MB_OK);
      Result := False;
    end;
  end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
var
  S: String;
begin
  S := 'Questo PC: ' + PaginaRuolo.CheckListBox.ItemCaption[PaginaRuolo.SelectedValueIndex] + NewLine;
  if ConCassa then S := S + Space + 'Cassa' + NewLine;
  if ConGestione then S := S + Space + 'Gestione' + NewLine;
  if ConServer then begin
    if GiaServer then S := S + Space + 'Server del negozio: aggiornamento' + NewLine
    else if Trasloco then S := S + Space + 'Server del negozio: trasloco da ' + PaginaTrasloco.Values[0] + NewLine
    else S := S + Space + 'Server del negozio nuovo, amministratore ' + Trim(PaginaAccount.Values[0]) + NewLine;
    S := S + NewLine + 'Per il server Windows chiederà i permessi di amministratore; la sua installazione ' +
         'scarica PostgreSQL da Internet e può durare qualche minuto.' + NewLine;
  end;
  Result := S;
end;

// Esegue PowerShell nascosto, uscita nel registro; restituisce il codice di uscita
function EseguiPowerShell(Parametri, Registro: String): Integer;
var
  Codice: Integer;
begin
  if not Exec(ExpandConstant('{cmd}'), '/c powershell.exe -NoProfile -ExecutionPolicy Bypass ' + Parametri +
              ' > "' + Registro + '" 2>&1', '', SW_HIDE, ewWaitUntilTerminated, Codice) then
    Codice := -1;
  Result := Codice;
end;

procedure InstallaServer;
var
  Parametri, FilePin: String;
  Codice: Integer;
begin
  WizardForm.StatusLabel.Caption := 'Installazione del server del negozio (finestra a parte, qualche minuto)...';
  Parametri := '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{tmp}\pacchetto\server_negozio.ps1') + '" -SenzaDomande';
  if PaginaOpzioni.Values[1] then Parametri := Parametri + ' -RetePrivata';
  if Trasloco then
    Parametri := Parametri + ' -Importa "' + RemoveBackslashUnlessRoot(PaginaTrasloco.Values[0]) + '"'
  else if ServerNuovo then begin
    // Il PIN passa in un file (il server lo legge e lo cancella), mai sulla riga di comando
    FilePin := ExpandConstant('{tmp}\amministratore.txt');
    SaveStringsToUTF8File(FilePin, [PaginaAccount.Values[1]], False);
    Parametri := Parametri + ' -Amministratore "' + Trim(PaginaAccount.Values[0]) + '" -FilePin "' + FilePin + '"';
  end;
  if ServerNuovo and (Trim(PaginaBackup.Values[0]) <> '') then
    Parametri := Parametri + ' -BackupCopia "' + RemoveBackslashUnlessRoot(Trim(PaginaBackup.Values[0])) + '"';
  if not ShellExec('runas', 'powershell.exe', Parametri, '', SW_SHOWMINIMIZED, ewWaitUntilTerminated, Codice) then
    MsgBox('Server NON installato: permessi di amministratore negati.' + #13#10 +
           'Rilanciare il programma di installazione e accettare la richiesta di Windows.', mbError, MB_OK)
  else if Codice <> 0 then
    MsgBox('Installazione del server NON riuscita (codice ' + IntToStr(Codice) + ').' + #13#10 +
           'Dettagli nel registro: ' + ExpandConstant('{%TEMP}') + '\mdr_server_negozio.log', mbError, MB_OK);
  DeleteFile(ExpandConstant('{tmp}\amministratore.txt'));
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Parametri, Registro: String;
  Codice: Integer;
begin
  if CurStep <> ssPostInstall then exit;
  WizardForm.StatusLabel.Caption := 'Installazione di cassa e gestione...';
  Registro := ExpandConstant('{tmp}\installa.log');
  Parametri := '-File "' + ExpandConstant('{tmp}\pacchetto\installa.ps1') + '" -Silenzioso -SenzaServer -Ruolo ' + Ruolo;
  if ConServer and PaginaOpzioni.Values[0] then Parametri := Parametri + ' -ConCassa';
  if (Ruolo = 'Cassa') or ((Ruolo = 'Tutti') and PaginaAvvio.Values[0]) then Parametri := Parametri + ' -AvvioAutomatico';
  Codice := EseguiPowerShell(Parametri, Registro);
  if Codice <> 0 then begin
    FileCopy(Registro, ExpandConstant('{%TEMP}') + '\mdr_installa.log', False);
    MsgBox('Installazione di cassa e gestione NON riuscita (cassa o gestione ancora aperte?).' + #13#10 +
           'Dettagli: ' + ExpandConstant('{%TEMP}') + '\mdr_installa.log', mbError, MB_OK);
    exit;
  end;
  if ConServer then InstallaServer;
end;
