# Passaggio di consegne — frontend (cassa e gestione)

Aggiornato il 14/10/2026, prima del cambio di PC. Branch: `frontend/cassa`.

## Ruoli (decisi dall'utente)

- **Frontend: tutto** (cassa `mdr-cassa` e gestione `mdr-gestione`) — sessione frontend.
- **Backend: solo backend** (`supabase/`, `infra/`, `docs/API.md`) — sessione backend,
  branch `worktree-backend-api-docs`, consegne in `docs/CONSEGNE_BACKEND.md` di quel branch.
- Il branch `worktree-desktop-due-app` è di una terza sessione che aveva iniziato a dividere
  il client in due programmi: va **unito** a `frontend/cassa` dalla sessione frontend
  (consegne in `docs/CONSEGNE_DUE_APP.md` di quel branch). Quella sessione non continua.

## Stato di `frontend/cassa` (9/10/2026)

Il client è diviso in due programmi (struttura della sessione due-app unita qui):
`src/ui` comune, `src/cassa` (`mdr-cassa`), `src/gestione` (`mdr-gestione`). Il branch backend
è unito fino ai carichi dalle fatture passive (`24c35f5`).

| Parte | Dove | Stato |
|---|---|---|
| Sessione col server (login, rinnovo una volta sola, richieste) | `src/locale/clientserver.*` | fatto, condivisa da sync e schede |
| Sincronizzazione (coda, articoli e operatori con margine 5 min, rifiutate "da verificare") | `src/locale/sincronizzatore.*` | fatto, provata con server vero |
| Cassa: operatore con nome e PIN, chiusura Z inviata, controllo orologio/terminale | `src/cassa/*` | fatto, `test_cassa_server` |
| Totali di chiusura dal registratore (`TotaliChiusura`) | `src/fiscal/stampantefiscale.h` | dal simulatore e dal driver Custom (`getDailyTotals` prima della Z) |
| Driver Custom RT (XML su HTTP, `/xml/printer.htm`) | `src/fiscal/customxml.*`, `test_custom` | fatto e provato col registratore finto `strumenti/rt-finto`; **da provare sull'RT vero in modalità addestramento** |
| Gestione: 11 schede sulle API | `src/gestione/*` | fatto, `test_gestione_server` |
| Carico da fattura passiva (`proposta_carico`) | `src/gestione/vistamagazzino.cpp` | fatto |
| Aggiornamento automatico (cassa e gestione) | `src/locale/aggiornatore.*`, `installazione/aggiorna.ps1` | fatto |
| Server di sviluppo | `strumenti/server-sviluppo/` | PostgreSQL + PostgREST v16.4 + gateway |

Test: 9 suite C++ verdi (`test_custom` anche contro il registratore finto con `MDR_RT_FINTO`); `test_gestione_server` e `test_cassa_server` con il server di sviluppo acceso.

## Funzioni della cassa (richieste dall'utente)

- Tastierino a schermo + tasti reparto per **articoli liberi** (prezzo + reparto; `250` = 2,50).
- Contanti: finestra con **immagini vere** di banconote e monete (Wikimedia, crediti in
  `src/desktop/risorse/euro/CREDITI.txt`), resto in grande.
- **Due scontrini paralleli** (F11), con ritorno automatico al primo; **Verifica prezzo** (F12).
- Reparti sopra, tastierino sotto; layout verificato a **1024×768**.
- **Schermata a linguette** (30/12/2026, 0.9.0): `src/cassa/schermatalinguette.*`, predefinita; quella a colonne
  resta in Aspetto. Temi comuni a cassa e gestione in `src/ui/stile.*` (colori sempre da `coloriAttuali()`).
- Tasto **Shopper 0,10** (articolo 8000000000002 come in SystemApp; quello da 0,05 tolto il 30/12/2026; altrimenti articolo libero al 22%) e
  **Ristampa** ultimo scontrino (Ctrl+P; sul Custom `printDuplicateReceipt`, da verificare sull'RT vero).
- **Cambio merce** (31/12/2026, non ancora pubblicato): `VistaVendite::cambio` → `VistaCassa::iniziaCambio` (`src/cassa/cambiomerce.h`).
  Due documenti: reso rimborsato in contanti, poi vendita in cui quel valore entra come contanti
  (`Carrello::credito`, `conCreditoIncassato`); server e registratore vedono un reso e una vendita normali.
- **Codice a barre dello scontrino** (31/12/2026, non ancora pubblicato): EAN-13 `99` + primi 8 caratteri dell'id della vendita
  (`codiceScontrino` in `src/core/barcode.*`), perché il numero del documento si sa solo dopo la stampa. **La forma di
  `printBarCode` sul K3-F vero non è verificata**: tre modi in `scriviBarcode` (`customxml.cpp`), si sceglie con «Prova barcode»
  (non fiscale), spento finché non si prova. Se il registratore lo rifiuta, lo scontrino esce senza.
- **Niente PIN** (31/12/2026, non ancora pubblicato): in cassa e in gestione si tocca il nome. Il server ignora il PIN
  (`accesso.token_pin`), così entrano anche casse e palmare di prima. Il palmare senza PIN dalla 1.5.0
  (rientra da solo col nome quando la sessione scade).
- **Reso / cambio** (31/12/2026, non ancora pubblicato): `l_reso` → `VistaVendite::chiediResoCambio` → `prepara(Reso|Cambio)`. Lettore
  + Invio con uno scontrino solo apre `DialogoReso`; lì il lettore aggiunge pezzi e il suo Invio non stampa mai.
- **Vendite rifatta** (31/12/2026, non ancora pubblicato): elenco a sinistra, prodotti a destra, quattro tasti sotto. La ricerca per
  prodotto (`ArchivioLocale::venditeConArticolo`) guarda tutti i giorni.
- **Loghi** (17/10/2026): cassa verde (registratore), gestione blu (cartella con grafico), in
  `src/<app>/risorse/icona.svg` → `icona.png` (finestra, `:/icona.png`) e `icona.ico` (eseguibile,
  `mdr-<app>.rc`). Per rifarli: rendere l'SVG a 256 px e creare l'.ico con le misure 16-256.
- Gestione: scheda **Palmare** (QR di configurazione dei palmari, libreria `src/third_party/qrcodegen`)
  e in **Operatori** i pulsanti *Nuovo utente* (`crea_utente`) e *Cambia password*.
- **Codice fiscale del cliente** sullo scontrino (16/10/2026, spese sanitarie detraibili): tasto
  *Cod. fiscale* (Ctrl+F), digitato o letto dal barcode della tessera sanitaria, controllo del
  carattere di controllo (`src/core/codicefiscale.*`, anche partita IVA). Proposto da solo al primo
  pagamento se nel carrello c'è un articolo `dispositivo_medico`. Sul Custom `fixedLines` con
  `pitch="B"` dopo le righe e prima dei pagamenti (manuale pag. 55): **posizione da verificare sull'RT
  vero**, e che il codice compaia nel documento commerciale e nei corrispettivi.

## POS

Custom **Silk 15"** (custom.biz/products/windows-linux/silk-windows): 1024×768 4:3, touch
capacitivo, Celeron J1900, 4 GB, probabilmente **Windows 10** (Qt 6.8 richiede 1809+; con
Windows 7 servirebbe Qt 5.15). Server: PC con **Windows 11**. Registratore: **Custom K3-F RT** (USB + Ethernet), driver XML in rete in `src/fiscal/customxml.*`.

## Aggiornamento automatico

- **Chiave nuova dal 30/12/2026 (0.9.4)**: le versioni fino alla 0.9.3 hanno quella vecchia e rifiutano gli
  aggiornamenti firmati con la nuova, vanno portate alla 0.9.4 a mano (Setup) una volta.
- Chiave privata: `%USERPROFILE%\.mondodelrisparmio\aggiornamenti_privata.pem` — **NON è nel
  repository**. Va copiata a mano sul nuovo PC (chiavetta), altrimenti non si possono più
  pubblicare aggiornamenti accettati dalle casse. Chiave pubblica: `src/locale/chiaveaggiornamenti.h`.
- Pubblicare: aumentare `VERSION` in `CMakeLists.txt`, poi `.\scripts\pubblica_aggiornamento.ps1 -Note "..."`
  (richiede `winget install GitHub.cli` + `gh auth login`; `-Prova` = senza caricare).
- Repository pubblico: casse e palmari si aggiornano senza token (gli aggiornamenti sono firmati).
  Il token fine-grained di sola lettura (Impostazioni > Aggiornamenti) serve solo con un repository privato.
- La 0.1.0 non si aggiorna da sola: la **0.2.0 va installata a mano** sul POS una volta.

## Prossimi passi

1. Driver **Custom K3-F RT**: scritto dal manuale "WEB SERVICES – Commands manual for 3rd generation
   fiscal devices" (Custom 0577200M000082 rev. 2.00, in `Downloads` dell'utente; documento riservato
   Custom: **non va copiato nel repository**). Da verificare sull'RT vero, già in servizio, quindi senza
   documenti fiscali (`mdr-prova-rt --controlla 0042-0008 --data gg/mm/aaaa` per reso e annullo):
   - servizio XML attivo e indirizzo IP fisso dell'RT; *Prova collegamento* in Impostazioni (getInfo +
     queryPrinterStatus, scritti in `<dati>\registratore\rt-AAAAMMGG.log`);
   - **HTTPS e autenticazione** (16/12/2026): l'indirizzo può essere `https://<ip>` (porta 443; certificato
     autofirmato accettato: solo `SelfSignedCertificate` e `HostNameMismatch`); `rt/user` e `rt/password`
     in `mdr-cassa.ini` (o *Utente RT* / *Password RT* in Impostazioni) mandano `Authorization: Basic`.
     La password sta in chiaro nell'ini, come gli altri dati della postazione;
   - **codici pagamento**: righe della tabella "(520) Modalità pagamento" della K3-F (configurazione
     esportata il 17/12/2026): contanti=1, carta/bancomat=3, satispay=8 (pagamento digitale), buono=5,
     non riscosso=6 (sospeso). Si impostano in *Impostazioni → Registratore*, in tabella. I codici "0
     contanti, 2 elettronico" indicati dal tecnico il 16/12/2026 la K3-F del negozio (firmware 15.04.05)
     li rifiuta: `printRecTotal paymentType="0"` -> status 3, scontrino annullato a 0,00 (registro del
     16/12, documenti 1-4). Manuale Web Services pag. 99: `paymentType` 1-30, l'attributo `index` non esiste (tolto).
     **Da verificare sull'RT vero** contanti=1 e carta=3;
   - **Prova collegamento** legge anche le aliquote programmate (`getVatTotalsOnDemand`, vat1..12/rate) e
     avvisa se l'IVA di un reparto del gestionale non torna (es. 5% non programmato). Il registratore
     finto (`rt_finto.py`) ha le stesse tabelle della K3-F: pagamenti 1-14 (paymentType 0 -> status 3),
     aliquote 22/10/4/0/5 (`--aliquote "22,10,4,0,0"` per la configurazione di prima);
   - **IVA dei reparti sull'RT** (17/12/2026, corretta lo stesso giorno: aliquota 5 = 5%, reparto N ->
     codice IVA N; da inviare dopo la Z e verificare con Prova collegamento): nella tabella "(120) Reparti" i reparti 1-5 hanno tutti
     codice IVA 1 (22%), e l'aliquota 5 non è programmata (0,00). Finché non si correggono,
     si manda l'IVA riga per riga: *Impostazioni → Registratore → Aliquote* 22% = 1, 10% = 2, 4% = 3;
     esente e 5% da definire;
   - **aliquote**: senza mappa si usa l'IVA del reparto (reparti dell'RT = reparti del gestionale) e le righe
     con più pezzi escono come prezzo di riga + riga "3 x 1,20"; con la mappa (`2200=1; 1000=2`) si manda
     `idVat` e la quantità vera (formato intero: da verificare);
   - reso (`beginRtDocRefund` + `printRecItem`) e annullo (`beginRtDocAnnulment` + `endFiscalReceipt`): la
     struttura esatta non è nel manuale, va confermata; prima il driver verifica con `checkOnly="1"`;
   - significato di `nClose` / `zSetNumber` (si assume: zSetNumber = Z fatte, documenti nella Z successiva);
   - totali di `getDailyTotals` (si assume: receiptsTot comprende i documenti poi annullati).
   - **giornata intera** (30/12/2026): `tests/test_giornata.cpp` fa con la finestra vera, il registratore
     finto e il server di sviluppo tutti i pagamenti, resi, annulli, rete caduta, due chiusure Z, e
     confronta cassa, registratore e server. Corretti: reso a pezzi con sconto (un centesimo di troppo),
     rimborso con carta segnato in contanti, annullo e Z con la risposta persa, annullo di uno
     scontrino di prima della Z, natura IVA della chiusura;
   - annullo di un documento di una Z precedente: si assume che il registratore lo conti nella
     giornata in cui si fa (`telematicCancelRecTot`);
   USB: non supportato (il manuale XML è solo per la rete) → resta il simulatore.
2. ~~Vista `v_bolli_trimestrali` nella scheda Fatture~~: fatto (`vistafatture`, `riepilogocommercialista`).
3. ~~Prima pubblicazione con `scripts/pubblica_aggiornamento.ps1`~~: fatto (release v0.4.0 e v0.4.1).
4. **Importazione dati da SystemApp**: fatta e provata sul server di sviluppo (15/10/2026). Piano,
   comandi e risultati in `docs/MIGRAZIONE_SYSTEMAPP.md`; script in `strumenti/importa-systemapp/`
   (`estrai.ps1` da LocalDB a CSV, `carica.ps1`/`carica.sql` con psql in una transazione). Decisioni
   dell'utente: giacenze negative così come sono, storico vendite solo 2025 e 2026. Database di SystemApp
   (dati reali, mai nel repository): chiavetta D: `SApp_Store_DATI`, copie di lavoro in
   `%USERPROFILE%\SystemApp_import` collegate a `(localdb)\SystemApp` (MDR_Dati, MDR_2025, MDR_2026).
   Sul PC nuovo LocalDB va reinstallato: winget non installa Express (404 / serve admin) → scaricare con
   `SQL2025-SSEI-Expr.exe /ACTION=Download /MEDIATYPE=LocalDB /QUIET /MEDIAPATH=<cartella>`, poi
   `msiexec /i SqlLocalDB.msi IACCEPTSQLLOCALDBLICENSETERMS=YES` (UAC), `SqlLocalDB create SystemApp -s`,
   copiare `.mdf` + `.ldf` sul disco interno (dalla chiavetta l'aggancio fallisce) e
   `CREATE DATABASE … ON (FILENAME=…),(FILENAME=…) FOR ATTACH`.
   - Il seed dei reparti (5%→4, esente→5) è diverso dal registratore vero (esente→4, 5%→5): `carica.sql`
     li allinea. Da dire alla sessione backend.
   - Giorno del passaggio: estrazione e caricamento rifatti dopo l'ultima Z di SystemApp (giacenze del momento).
   - Da ricordare all'utente: cancellare `D:\MDR_import` (copia fallita) e `Downloads\custom\Custom.dll` (falso).
5. **Importa da file** in mdr-gestione (Articoli, Barcode, Clienti, Fornitori, Giacenze; CSV ed Excel .xlsx):
   `src/gestione/filetabella.*`, `importazione.*`, `importatore.*`, `dialogoimportazione.*`; test
   `test_importazione` (con `MDR_SERVER_SVILUPPO` anche contro il server; `MDR_IMPORTA_ARTICOLI=<csv>` per le
   prestazioni con un file vero).

## Affidabilità della cassa (12/11/2026)

- **Simulatore sempre dichiarato**: `StampanteFiscale::simulato()`; la cassa mostra in basso la striscia rossa
  "SIMULATORE: NON esce nessuno scontrino" (stessa etichetta `rt_addestramento` dell'addestramento). Prima una
  cassa senza indirizzo del registratore, o configurata USB, vendeva sul simulatore senza dirlo.
- **Una sola cassa per cartella dati** (`QLockFile` `mdr-cassa.lock` in `main.cpp`): la seconda avvisa ed esce.
  Per aprirne un'altra di prova: `mdr-cassa --dati <altra cartella>`.
- **Documenti emessi ma non salvati** (`OperazioniCassa::impostaCartellaRecupero`, `recuperaNonSalvate`): se
  l'archivio SQLite rifiuta vendita, reso, annullo o chiusura dopo che il registratore ha emesso, i dati vanno
  in `<dati>\non-salvate\*.json` e all'avvio tornano nell'archivio e nella coda (senza doppioni). Test:
  `test_locale`, `documenti_non_salvati_recuperati`.
- **Giornale della cassa su disco**: `<dati>\giornale\cassa-AAAAMMGG.log`, 90 giorni (prima era solo a schermo
  e si perdeva alla chiusura, compresi i dati di una vendita non salvata).
- Da fare ancora: prova sull'RT vero (`mdr-prova-rt`, vedi sopra); etichette Brother QL570 di SystemApp,
  se servono. Bilance: il negozio non ne ha, non si fanno.

## Preparazione della prova in negozio (16/11/2026)

- **Versione 0.3.0** (mai pubblicata su GitHub: pacchetto fatto a mano con `scripts\crea_pacchetto.ps1`,
  `dist\MondoDelRisparmio-0.3.0.zip`). Per pubblicarla serve ancora `gh` (non installato su questo PC).
- **`mdr-prova-rt` nel pacchetto**: si compila sempre (target nel `CMakeLists.txt` principale, non più in
  `tests/`) e si installa con cassa e gestione; `installazione\ProvaRegistratore.bat` lo guida (IP, solo
  letture, poi documenti di prova se il registratore è in addestramento). Registro in `Documenti\prova-rt`.
- **Reparti iniziali dell'archivio locale** allineati al registratore vero (esente→4, 5%→5): valgono per una
  cassa non ancora sincronizzata. `supabase/seed.sql` (solo sviluppo) ha ancora 4 e 5 scambiati: è dell'area
  backend, sul server vero li allinea `carica.sql`.
- Provato: verifica completa (C++ con server di sviluppo appena creato, database, SDI, contratto HTTP);
  pacchetto installato in una cartella di prova senza MSYS2 nel PATH, `mdr-prova-rt` contro `rt-finto`
  (10 passi su 10), cassa che riparte dopo una chiusura brusca, seconda copia che avvisa.
- `test_gestione_server` falliva al secondo giro sullo stesso database (conteggi di clienti, sottoscorta e
  fatture passive cambiati dagli altri test): ora accetta anche il database già usato. Il carico dalla
  fattura di prova resta saltato se il server non è appena ricreato (`avvia.ps1 -Nuovo`).
- **Scontrino con esito incerto** (`StampanteCustomXml::documento`): se la risposta si perde e il registratore
  non risponde nemmeno alla lettura dell'ultimo documento, si riprova (3 letture, 3 secondi di pausa). Se resta
  incerto il driver ricorda numero e totale (`m_incerto`): quando il cassiere ripete il pagamento e l'ultimo
  documento è nuovo con quel totale, lo si registra senza ristamparlo. Vale finché la cassa resta aperta
  (non è salvato su disco). Test in `test_custom` (`risposta_persa_registratore_*`, `esito_incerto_*`).

## Tasti delle linguette e disposizione di base (31/12/2026, 0.9.7)

- La disposizione di una cassa nuova sta in `tastiDelProgramma` e `AspettoCassa::paginePredefinite`; la blocca la
  prova `disposizione_di_base`. Una cassa già personalizzata tiene la sua.
- Anche le linguette del programma si modificano (tranne «Reparti e articoli»): icona a scelta, spostamento
  trascinando o con le frecce, «Tasti iniziali» per tornare indietro.
- Un tasto reparto può valere `iva2200`: il reparto si trova con l'aliquota, perché i numeri cambiano da un
  registratore all'altro.
- Scontrino emesso: `pulisci_scontrino_secondi` (20; 0 = resta fino al prossimo prodotto). Quattro secondi fra una
  ristampa e l'altra.
- Etichetta da scaffale 60×33 mm, 24 per foglio, primo formato. Mai stampata su carta: da provare.

## Schermo e Impostazioni della cassa (31/12/2026, 0.9.6)

- **`src/ui/schermo.*`**: `--schermo-intero` (collegamenti già installati) vuol dire "postazione cassa": schermo intero solo se
  `schermoTouch()`, altrimenti finestra massimizzata. La scelta a mano sta in `finestra/schermo` del file .ini (automatico, intero,
  finestra): serve per gli schermi touch vecchi, che per Windows sono un mouse. Senza l'opzione la cassa è sempre in finestra.
- **`VistaImpostazioni`** è condivisa: `preparaGestione()` (com'era) e `preparaCassa()`, cinque pagine grandi: Comandi, Server,
  Registratore, Pagamenti e IVA, Assistenza. L'esito delle azioni si legge in fondo (`impostazioni_esito`), non solo nel registro.
- `tastoGrande` e i colori `kArancio`, `kVerde`, `kBlu` sono in `comune.h`, usati da Vendite e Impostazioni.
- Anche **Aspetto** è a pagine grandi. `ingrandisciPagina()` e `ingrandisciLinguette()` (`stile.h`) fanno campi, spunte e righe alti: il
  carattere va messo nel foglio di stile, perché con `setFont` al cambio di stile torna piccolo (`test_cassa: aspetto_in_grande`).
- Il riconoscimento del touch è provato solo su un PC senza touch.

## Note per lavorare con l'utente

- Scrive in italiano; risposte in italiano. Codice, commenti e messaggi in italiano.
- Vuole vedere l'interfaccia (aprire l'app o screenshot) prima di andare avanti.
- Commit solo quando lo chiede; branch `frontend/cassa` (mai direttamente su `main`).
- Compilare: `$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"; cmake --preset msys2-debug; cmake --build --preset debug; ctest --preset debug`.
  Se la cassa è aperta, rinominare `build\debug\bin\mdr-cassa.exe` invece di chiuderla.

## Conta dal computer con la pistola (1/1/2027, 0.9.8)

`DialogoInventari` (Gestione > Magazzino > Inventario…) lavora come il palmare, sulla stessa conta:
scritte grandi, «già contato» con quanti e da chi, *In tutto sono questi*, *Ogni lettura conta 1 pezzo*,
`3x12`, *Togli l'ultima conta*, codici non trovati tenuti sul computer (`inventario/da_sistemare/<id>`).

- Un codice letto con il cursore sulla quantità si rifiuta: più di 6 cifre, oppure scritto alla velocità di una
  pistola (`lettaDallaPistola`).
- Un doppio Invio conta una volta sola; se il server non risponde si riprova con lo stesso id.
- Le conte non hanno più l'ubicazione «gestione»: la correzione annulla le conte una per una, anche quelle dei palmari.
