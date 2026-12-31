# Installare il gestionale in negozio

Guida per chi installa: server, PC dell'ufficio, casse, operatori. Si fa una volta, in quest'ordine.
Le immagini vengono da una **simulazione automatica** dell'installazione completa
(`tests/test_simulazione_installazione.cpp`): a ogni versione si rifà, e se un passo cambia la
simulazione se ne accorge. I nomi e i dati delle immagini sono di prova.

| Cosa serve | Dove |
|---|---|
| PC del server, acceso negli orari del negozio, nella rete del negozio | ufficio o retro |
| PC dell'ufficio con la **gestione** (`mdr-gestione`) | anche lo stesso PC del server |
| Un PC per cassa con la **cassa** (`mdr-cassa`) e il registratore Custom in rete | banco |
| Pacchetto di installazione dei programmi (`Installa.bat`) | chiavetta o download |
| Per ogni registratore: **indirizzo IP fisso** e servizio Web/XML attivo | dalle impostazioni del registratore |

Non servono chiavi da copiare, email o password: il server si trova da solo nella rete e ogni
persona ha solo **nome e ruolo**.

---

## 1. Il server (una volta)

Sul PC del server, come da [infra/windows/README.md](../infra/windows/README.md):

1. Installare **PostgreSQL** (installatore ufficiale, versione 16 o 17) e annotare la password di `postgres`.
2. Collegare il **disco per la seconda copia dei backup** (disco esterno o NAS).
3. Da **PowerShell come amministratore**, nella cartella del progetto:

   ```powershell
   .\infra\windows\installa_server.ps1 -BackupCopia E:\BackupNegozio -Amministratore Mario
   ```

   Chiede la password di `postgres`, poi installa e avvia tutto
   (servizi, backup, firewall). L'amministratore entra poi in gestione toccando il suo nome (**`Mario`**).

Il server deve restare acceso mentre si installano gli altri PC: è lui che si fa trovare.

## 2. La gestione sul PC dell'ufficio

Eseguire `Installa.bat` e aprire **Mondo del Risparmio — Gestione**. Al primo avvio parte la
prima installazione guidata.

| | |
|---|---|
| ![Benvenuto](immagini/installazione/01_gestione_benvenuto.png) | **Benvenuto**: lasciare *Collegare al server del negozio* e premere *Avanti*. |
| ![Server trovato](immagini/installazione/02_gestione_server_trovato.png) | **Server del negozio**: si cerca da solo; quando compare *Collegamento riuscito* premere *Avanti*. Se dice *Nessun server trovato*: il server è acceso? Il PC è nella rete del negozio? In alternativa scrivere l'indirizzo del server (es. `192.168.1.10`) e *Prova collegamento*. |
| ![Pronta](immagini/installazione/03_gestione_pronta.png) | **Fine**: *Inizia a lavorare*. |
| ![Nome](immagini/installazione/05_gestione_accesso.png) | Solo la prima volta: scrivere il proprio **nome** (anche con le lettere sullo schermo), *Entra*. Le altre volte il nome è già lì: basta toccarlo. |

Sul PC del server la gestione si apre da sola quando si accende il PC.
A ogni apertura si tocca il proprio **nome**: le schede compaiono dopo. In basso a destra *Esci / cambia utente*.

## 3. Operatori e casse (dalla gestione)

Scheda **Operatori**. In alto le persone, in basso le casse.

![Operatori](immagini/installazione/06_operatori.png)

### Gli utenti

*Nuovo utente…* per ogni persona. Lo stesso nome vale in gestione, in cassa e sul palmare.

| | |
|---|---|
| ![Nuovo utente](immagini/installazione/07_nuovo_utente.png) | **Nome** (quello che compare in cassa), **Ruolo**. *Salva*. |
| ![Utente creato](immagini/installazione/08_utente_creato.png) | L'utente compare nell'elenco; alle casse arriva da solo. |

Ruoli: **cassiere** solo cassa; **magazziniere** magazzino, ordini e articoli; **responsabile**
tutta la gestione; **amministratore** anche utenti e casse.

*Elimina* toglie una persona: non entra più da nessuna parte, le vendite già fatte restano col suo nome.

### Le casse

Non c'è niente da preparare: una cassa si aggiunge **dal suo PC** (passo 4) e compare qui da sola.
*Elimina cassa* la toglie: prima guardare che in basso, sulla cassa, le operazioni da inviare siano zero.

## 4. La cassa sul suo PC

Prima: registratore acceso e in rete.
Eseguire `Installa.bat` e aprire **Mondo del Risparmio — Cassa**.

| | |
|---|---|
| ![Benvenuto](immagini/installazione/09_cassa_benvenuto.png) | *Collegare al server del negozio*, *Avanti*. |
| ![Server trovato](immagini/installazione/10_cassa_server_trovato.png) | Il server si trova da solo, *Avanti*. |
| ![Chi installa](immagini/installazione/11_cassa_accesso.png) | **Nome di un amministratore**, *Avanti*. Serve una volta sola. |
| ![Registratore](immagini/installazione/12_cassa_registratore.png) | **Codice della cassa**: è già proposto quello libero (`CASSA1`, `CASSA2`…); **Registratore in rete** con il suo indirizzo IP; *Prova registratore*: deve comparire la matricola. Se dice *addestramento*, gli scontrini non sono fiscali: va tolto prima di vendere. Con *Avanti* la cassa si collega al server. **PC della cassa cambiato**: scrivere il codice di quella vecchia e mettere la spunta *Questo PC prende il posto di quello di prima*. |
| ![Pronta](immagini/installazione/13_cassa_pronta.png) | Riepilogo, *Inizia a lavorare*. |

### Cassa su un PC con Linux

La cassa va anche su Linux (server e gestione restano su Windows): serve se il PC della cassa ha un
Windows vecchio. Provata su **Debian 13 a 64 bit con Xfce**; bastano 4 GB di memoria.

1. Prima di cancellare Windows: copiare da quel PC quello che serve, o meglio montare un disco nuovo e
   tenere da parte quello di prima.
2. Installare Debian 13 scegliendo **Xfce** e la lingua italiana. Alla domanda sulla password di *root*
   lasciare vuoto: così l'utente creato può installare i programmi.
3. Copiare sul PC `MondoDelRisparmio-<versione>-linux-amd64.tar.gz`, tasto destro, *Estrai qui*.
4. Nella cartella estratta: tasto destro, *Apri terminale qui*, e scrivere `sudo bash installa.sh`.
   Mette le librerie, toglie la password all'accensione, spegne salvaschermo e risparmio energia.
5. Riavviare: la cassa si apre da sola, poi si continua come nella tabella qui sopra.

Gli aggiornamenti arrivano da soli come su Windows. Le barre di Xfce sono nascoste: tornano portando il
dito o il mouse sul bordo dello schermo.

## 5. Prova di vendita

| | |
|---|---|
| ![Operatore](immagini/installazione/14_cassa_pin.png) | Al primo articolo la cassiera tocca il suo **nome**. |
| ![Scontrino](immagini/installazione/15_cassa_scontrino.png) | Passare qualche articolo (o prezzo + reparto). |
| ![Resto](immagini/installazione/16_cassa_resto.png) | *Contanti*, importo ricevuto: scontrino emesso, il **resto** compare in grande e il cassetto si apre. In basso: operatore, operazioni da inviare (vanno a zero da sole), terminale e registratore. |

In gestione, scheda Operatori, la cassa risulta collegata (*Ultimo collegamento*):

![Cassa collegata](immagini/installazione/17_cassa_collegata.png)

Con il registratore già in servizio ogni vendita è uno scontrino vero: per provare senza scontrini usare
la **modalità prova** (Impostazioni → Registratore) e `ProvaRegistratore.bat` (vedi la lista completa in [PASSAGGIO.md](PASSAGGIO.md)).

## 6. Palmari

Scheda **Palmare** della gestione: installare l'APK e leggere il **QR** con il palmare (server e
chiave in un colpo solo), poi ognuno entra col suo nome (il palmare chiede ancora un PIN: vanno bene 4 cifre qualsiasi). Gli aggiornamenti del
palmare arrivano da soli; Android chiede solo di confermare l'installazione di una versione nuova.

---

## Se qualcosa non va

| Cosa si vede | Cosa fare |
|---|---|
| *Nessun server trovato* | Server acceso? PC nella stessa rete (stesso Wi-Fi o cavo del negozio)? Scrivere l'indirizzo del server e *Prova collegamento*. Ultima strada: *Apri chiavi.txt…* (`config\chiavi.txt` sul server). |
| *Nessun utente si chiama così* | Il nome è quello scritto in Operatori. |
| *Il registratore non risponde* | Indirizzo IP del registratore (menu Rete del registratore), cavo di rete, servizio Web/XML attivo. |
| In cassa **SIMULATORE: NON esce nessuno scontrino** | La cassa non ha il registratore: Impostazioni → registratore in rete con l'indirizzo, poi riavviare. |
| *Questa cassa non è collegata* | Impostazioni → *Collega la cassa…*, nome di un amministratore. |
| Un utente non compare in cassa | È disattivato, oppure la cassa non si è ancora sincronizzata. |

Per rifare la prima installazione su un PC: avviare il programma con `--prima-installazione`.

## Per chi sviluppa: rifare la simulazione

```powershell
.\strumenti\server-sviluppo\avvia.ps1 -Nuovo -Sfondo      # database nuovo: la simulazione crea giulia e CASSA2
$env:MDR_SERVER_SVILUPPO = "http://127.0.0.1:8000"
$env:MDR_CHIAVE_SVILUPPO = "<chiave stampata da avvia.ps1>"
$env:MDR_SCREENSHOT = "$PWD\docs\immagini\installazione"
$env:QT_QPA_PLATFORM = "offscreen"; $env:QT_QPA_FONTDIR = "C:\Windows\Fonts"   # senza finestre a schermo
.\build\debug\bin\test_simulazione_installazione.exe
```
