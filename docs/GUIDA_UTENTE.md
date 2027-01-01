# Guida per il negozio

Come si usano ogni giorno la **cassa**, la **gestione** e il **palmare**. Per installare server,
PC, casse e operatori: [GUIDA_INSTALLAZIONE.md](GUIDA_INSTALLAZIONE.md).

### Primo avvio su un PC nuovo

Cassa e gestione, aperte la prima volta, propongono la **prima installazione guidata**:

1. *Collegare al server del negozio* (o *Solo per provare*, con gli articoli di esempio).
2. Server: si **cerca da solo** nella rete del negozio (il server dev'essere acceso) e compila
   indirizzo e chiave. Se non si trova: scrivere solo l'indirizzo del server (es. `192.168.1.10`),
   la chiave la dà il server; come ultima strada *Apri chiavi.txt…* (`config\chiavi.txt` sul server).
3. Solo cassa: il nome di un amministratore, una volta sola: la cassa si collega e resta collegata.
   Nella gestione si tocca il proprio nome a ogni apertura. A destra ci sono gli **anni**: è già scelto quello in
   corso. Con un anno passato si aprono solo Vendite, Fatture e Chiusure, da guardare ed esportare; in alto
   resta scritto l'anno, con il tasto per tornare a oggi. Si cambia anche dal tasto **Anno** in basso.
4. Solo cassa: codice (già proposto: CASSA1, CASSA2…) e indirizzo IP del registratore, con *Prova registratore*
   (avvisa se è in addestramento).

*Più tardi* la ripropone al prossimo avvio. Per rifarla: avviare il programma con
`--prima-installazione`. Tutto si può cambiare anche dopo, nella scheda Impostazioni.

---

## 1. La cassa (`mdr-cassa`)

### Inizio giornata

1. Accendere il registratore telematico, poi aprire la cassa.
2. Premere **F1** (o il tasto **Operatore**), toccare il proprio nome (senza PIN). Se in negozio
   c'è un utente solo, la cassa lo sceglie da sola.
3. In basso a destra si vede lo stato: operazioni in coda verso il server, terminale, registratore.
   Se compare **OROLOGIO DELLA CASSA SBAGLIATO** sistemare l'ora di Windows prima di vendere.

La cassa vende anche se il server non risponde: le vendite restano in coda e partono da sole
quando la rete torna (in basso: "N operazioni da inviare").

### La schermata

A **sinistra**, in alto, il riquadro grande: quanto c'è **da pagare**; dopo lo scontrino il **RESTO** (o il
tipo di pagamento), con **pezzi** e **totale**. Sotto si forma lo scontrino, riga per riga; quello
appena emesso resta in vista venti secondi, o meno se si passa un altro articolo. Il tempo si cambia in
**Aspetto → Schermo → Scontrino emesso**.

A **destra**, sopra, i tasti divisi in pagine: si tocca la linguetta e si apre la sua.

| Linguetta | Cosa c'è |
|---|---|
| **Menù** | contanti, carta, i tre **reparti** 22%, 10% e 5% (prima il prezzo sul tastierino), **reso / cambio**, codice fiscale, sconto, annulla |
| **Altri Pagamenti** | contanti, carta, non riscosso |
| **Scontrino** | codice fiscale, ristampa, sconto, articolo libero, verifica prezzo, codice lotteria |
| **Cassa** (di lato) | fondo cassa, prelievo, rapporto di cassa, cambia operatore, chiusura Z |
| **Fattura** (di lato) | fattura dell'ultimo scontrino, o di uno da scegliere |
| **Sistema** (di lato) | stile e aspetto, guida dei tasti, giornale del registratore |

La linguetta *Reparti e articoli* (reparti e tasti rapidi) c'è ma è nascosta: si accende da Aspetto. Per togliere
una riga dallo scontrino si tocca la **✕** accanto; la quantità si scrive prima (`3*`) o toccandola sulla riga.

I tasti di queste pagine si cambiano, si tolgono e se ne aggiungono: vedi *Linguette* in Aspetto.

Sotto, il **tastierino** e i tasti di sempre: Apri cassetto, Shopper, Cerca articolo (l'operatore si cambia
da **Cassa → Cambia operatore**). **Sconto** apre una finestra coi numeri da toccare, virgola compresa.
Chi preferisce la schermata di prima, a colonne, la rimette in **Aspetto → Schermata**.

### Vendere

| Cosa | Come |
|---|---|
| Articolo | leggere il barcode, o scrivere il codice e premere Invio |
| Più pezzi | `3*` prima del codice (es. `3*1001`), oppure il tasto **X** del tastierino |
| Articolo a peso | si legge l'articolo e la cassa chiede i kg (`0,350`) |
| Articolo libero | prezzo sul tastierino e poi il **tasto del reparto**: `250` + reparto = 2,50 € (con la virgola: `2,50`) |
| Articolo libero con descrizione | **Articolo libero (F2)** |
| Tasti rapidi (shopper, ecc.) | un tocco; un numero prima è la quantità (`3` + Shopper = 3 sacchetti) |
| Cambiare quantità | **toccare la quantità della riga** (o riga scelta e **F9**), scrivere col tastierino, **Invio** o un tocco altrove per salvare |
| Togliere una riga | la **✕** rossa in fondo alla riga (oppure scegliere la riga e **F4**) |
| Sconto | **Sconto (F3)**: % sulla riga, % sul totale, € sul totale, oppure **Arrotonda a…** (es. 5,23 → 5,00) |
| Prezzo di un articolo senza venderlo | **Verifica prezzo (F12)** e poi leggere l'articolo |
| Codice fiscale sullo scontrino | **passare la tessera sanitaria sotto il lettore**, in qualsiasi momento dello scontrino: va sullo scontrino da solo. A mano, o per una partita IVA: **Cod. fiscale (Ctrl+F)**. Con un dispositivo medico e senza codice la cassa lo chiede da sola |
| Annullare lo scontrino in corso | **Annulla scontrino (F8)** |

### Due clienti insieme

I tasti **Scontrino 1** e **Scontrino 2** (sotto lo scontrino) sono due scontrini separati (quello in uso è
colorato): si mette in attesa il primo (cliente che cerca il portafoglio), si serve il secondo, poi
si torna al primo. **F11** passa dall'uno all'altro.

### Comandi usati di rado

Stanno nelle linguette **Scontrino**, **Cassa** e **Sistema**. Nella schermata a colonne sono in
**Cassa…**, sotto le righe: un tocco e si torna alla vendita. I tasti F
funzionano sempre, anche con un'altra pagina aperta.

### Pagare

Il modo più svelto: scrivere quanto dà il cliente e toccare **Contanti**. Un importo più basso del
totale vale come acconto. Chi vuole un tasto per ogni banconota lo aggiunge da *Linguette*. **Contanti (F5)** apre la finestra dei tagli: toccare le banconote ricevute, la cassa mostra il
resto. Con i **contanti fissi** (vedi Aspetto) banconote, monete e resto stanno sempre sullo
schermo: si toccano mentre si passano gli articoli, poi **Incassa contanti** (o F5). Senza
toccare niente si incassa l'importo esatto; un importo scritto nel campo (es. `2000` o `20,00`)
vale come ricevuto. **Carta (F6)**, **Bancomat (F7)**; **Non riscosso** è in *Altri Pagamenti*.
Si possono combinare: parte in contanti e il resto con la carta; lo scontrino esce quando il
totale è coperto. **Ristampa (Ctrl+P)** fa una copia dell'ultimo scontrino;
per un'altra copia si aspettano quattro secondi, così un tocco ripetuto non ne stampa tre.

### Reso, cambio e annulli

Il cliente riporta qualcosa: tasto **Reso / cambio** nella pagina Menù. La cassa chiede cosa vuole:

- **RESO**: riporta la merce e riprende i soldi;
- **CAMBIO**: riporta la merce e prende altro, si paga solo la differenza.

Poi, in tutti e due i casi:

1. **Leggere col lettore** lo scontrino (codice a barre in fondo) o il **prodotto**. Si cerca in tutti i giorni. Se gli scontrini
   con quel prodotto sono più di uno si tocca quello giusto, poi **AVANTI**. Senza lettore: tasto **123** e il numero dello scontrino.
2. **Cosa riporta il cliente?** Leggere i prodotti col lettore o toccare **+** (**Tutti** per la riga intera).
3. **Reso**: scegliere come si rendono i soldi (è già proposto il pagamento dello scontrino) e **STAMPA IL RESO**.
   In contanti si apre il cassetto.
4. **Cambio**: **AVANTI** torna alla cassa.
   - Si leggono i prodotti nuovi. Lo schermo dice **DA PAGARE** o **DA RENDERE**: solo la differenza.
   - Si paga la differenza in contanti o con la carta; se è alla pari o c'è da rendere, basta toccare **Contanti**.
   - Escono due documenti: il reso e lo scontrino nuovo. Fino a quel momento non si stampa niente e con **Annulla** si torna indietro.
   - Se esce il reso ma non lo scontrino nuovo (carta finita, registratore spento), rimettere a posto e ripetere **solo il
     pagamento**: il reso non esce due volte.

Il codice a barre dello scontrino si può leggere anche direttamente alla cassa: si apre quello scontrino e si sceglie sotto.

### Gli scontrini fatti (scheda Vendite)

A sinistra gli scontrini del giorno (frecce, calendario o **Oggi** per cambiarlo), a destra i prodotti di quello toccato, sotto i
tasti: **Annulla scontrino**, **Fattura**, **CAMBIO**, **RESO**. In rosso i resi, in grigio gli annullati.
**Annulla scontrino** lo annulla tutto (solo se non ci sono già resi: se ce ne sono, si fa il reso di quello che resta).

Il **codice a barre in fondo allo scontrino** si accende una volta sola: *Impostazioni → Registratore → Prova barcode*. Esce un
foglietto non fiscale; se il codice a barre c'è, **Salva** e riavviare la cassa. Vale per gli scontrini da lì in poi, e si legge sulla
cassa che li ha fatti; quelli di prima si cercano col numero.

### Le impostazioni della cassa

La prima pagina, **Comandi**, dice in grande come va: server, registratore, vendite ancora da inviare (in rosso quello da guardare).
Sotto, un tasto per ogni cosa:

- **Aggiorna prezzi e vendite**: manda le vendite e prende i prezzi nuovi subito (lo fa già da sola ogni minuto);
- **Prova il registratore** e **Stampa di prova**: controllano il registratore, senza scontrini fiscali;
- **Cerca una versione nuova**: quando c'è, il tasto diventa verde e la installa;
- **Metti in finestra / a schermo intero**, **Riduci a icona**, **Riavvia la cassa**, **Chiudi la cassa**.

Le altre pagine (Server, Registratore, Pagamenti e IVA, Assistenza) si toccano una volta sola: dopo una modifica **Salva**, e in fondo
compare «Salvato».

**Schermo intero**: se lo schermo è touch la cassa si apre a schermo intero, bloccata; se è uno schermo normale si apre grande ma in
finestra, con la barra del computer e la X. Si cambia col tasto in Comandi e la cassa se lo ricorda.

### Fattura dalla cassa

1. Incassare e stampare lo scontrino come sempre.
2. Linguetta **Fattura → Fattura ultimo scontrino** (per uno di prima: **Fattura di un altro scontrino**, oppure
   scheda **Vendite → Fattura**).
3. Cercare il cliente per nome, partita IVA o codice fiscale e toccarlo. Se non c'è, **Cliente nuovo**.
4. Controllare i dati e toccare **Emetti fattura**: articoli, importi e pagamento sono quelli dello scontrino.

Serve il server acceso (è lui che dà il numero). La fattura parte da sola se le fatture elettroniche sono
collegate; lo stato si vede in Gestione, scheda **Fatture**. Uno scontrino si fattura una volta sola.

### Codice lotteria

Passati gli articoli, leggere il codice dal telefono del cliente col lettore, oppure linguetta **Scontrino →
Codice lotteria**. Vale solo se si paga tutto con carta o bancomat, da 1 euro in su, e non insieme al codice
fiscale (l'ultimo messo toglie l'altro). Se si paga in contanti lo scontrino esce lo stesso, senza lotteria.

### Fondo cassa, prelievi e rapporto

Linguetta **Cassa**:

- **Fondo cassa**: la mattina, i soldi messi nel cassetto per i resti. Si può ripetere;
- **Prelievo**: ogni volta che si tolgono soldi (banca, spese);
- **Rapporto di cassa**: venduto, incassi e quanti contanti devono esserci nel cassetto, senza chiudere la giornata.
  Scrivendo quanto si è contato dice se torna o quanto manca. **Stampa** fa uscire un foglio non fiscale.

Un fondo sbagliato si corregge con un prelievo, e viceversa. Dopo la **Chiusura Z** si riparte da zero: il fondo va
rimesso. Il rapporto della giornata chiusa si rivede con **Prima dell'ultima chiusura Z**. Questi dati restano sulla
cassa: in Gestione non si vedono.

### Fine giornata

**Chiusura Z** (linguetta **Cassa**, oppure **F10**): la cassa mostra il riepilogo (vendite, resi, incassi per pagamento, IVA) e
chiede conferma. Prima vanno chiusi gli scontrini in attesa. Dopo la Z la cassa installa gli
aggiornamenti, se ce ne sono.

### Aspetto della cassa (scheda Aspetto)

Ogni cassa ha il suo aspetto, salvato su quel PC. Quattro pagine: **Schermo**, **Tasti rapidi**, **Tasti reparto**, **Linguette**.

- **Colori**: un tasto per stile, chiaro, azzurro, blu notte, scuro, alto contrasto (per luce forte o vista
  stanca). Cambia appena scelto;
- **Schermata**: a linguette, oppure a colonne (l'unica che si personalizza trascinando i pezzi);
- **Scritte della cassa**: normale, grande, molto grande;
- **Scontrino emesso**: resta a sinistra fino al prossimo prodotto, oppure si cancella dopo i secondi scelti
  (da 2 a 60). Il resto da dare rimane in grande fino a mezzo minuto;
- **Personalizza la schermata della cassa…** (solo a colonne): si apre una finestra sopra la cassa e ogni modifica
  si vede subito. Si scelgono i pannelli (scontrino, giornale, tasti reparto e rapidi, tastierino,
  comandi, **contanti fissi**), in quale colonna stanno e in che ordine, la larghezza delle colonne,
  **Scambia sinistra e destra** (mancini, posizione dello scanner), quali comandi mostrare e in che
  ordine (un comando tolto va nella pagina **Altro…** e resta sul suo tasto F; all'inizio ci sono
  chiusura Z, operatore, quantità e storno), quanti tasti per riga, le colonne Prezzo e
  Sconto dello scontrino, tema e testo. **Salva** la tiene, **Annulla** torna a com'era;
- **Tasti reparto**: quali reparti mostrare, basta toccare la riga;
- **Tasti rapidi**: scritta, codice dell'articolo, colore, prezzo se l'articolo non c'è e **pagina**
  (es. Frutta, Pane, Casa). Con più pagine la cassa mostra delle linguette sopra i tasti; fino a
  8 pagine da 12 tasti. Senza pagina il tasto va nella prima ("Rapidi");
- **Schermata per il cliente** sul secondo monitor (per quando ci sarà un monitor compatibile col POS).

#### Linguette e tasti (Aspetto → Linguette)

Si cambiano i tasti delle linguette che ci sono già (Menù, Scontrino, Cassa…) e se ne aggiungono di
proprie. I tasti di *Reparti e articoli* si scelgono invece in **Tasti reparto** e **Tasti rapidi**.
Ogni modifica vale subito, senza Salva.

- **+ Nuova**: si scrive il nome, poi **+ Tasto** per ogni tasto (fino a 16). Il tasto può essere una
  **funzione** della cassa (contanti, sconto, reso, cassetto, chiusura Z…), un **articolo** (col lettore o
  cercandolo per nome), un **reparto** (prima il prezzo sul tastierino) o una **banconota**. Poi scritta,
  colore e **Icona…**, il disegno accanto alla scritta (o nessuno).
- Per spostare un tasto si trascina su un altro, col dito o col mouse: i due si scambiano di posto.
- Un tocco su un tasto lo sceglie: sotto si modifica, si toglie o si sposta con le frecce (◀ ▲ ▼ ▶). Un altro
  tocco lo apre.
- In cima: nome, **In alto** o **Di lato**, **Si vede**/**Nascosta**, colore. Con ▲ ▼ si cambia l'ordine: la
  prima dell'elenco è quella che si apre all'avvio.
- **Tasti iniziali** (su quelle del programma) rimette i tasti di partenza solo in quella linguetta.
- **Copia** fa una linguetta uguale a quella scelta.
- Si vedono al massimo 5 linguette in alto e 6 di lato. Un tasto Contanti in vista deve esserci sempre: se
  manca, torna da solo in Menù.
- **Come prima** rimette le linguette di partenza e cancella quelle aggiunte.

Valgono per la schermata a linguette e solo per quella cassa.

**Salva** cambia subito la cassa.

---

## 2. La gestione (`mdr-gestione`)

Si usa su un monitor normale. Si accede dalla voce **Impostazioni** (in fondo al menu a sinistra)
con l'utente del negozio. Il **menu a sinistra** porta alle varie parti: in alto
quelle di ogni giorno, sotto le altre divise in gruppi; le voci con un numero tra
parentesi hanno qualcosa da fare (es. "Magazzino (2)"). **Alt+1**, **Alt+2**… passano da una voce
all'altra. Passando il mouse su titoli e tabelle compare una breve spiegazione; il tasto ⟳ aggiorna.

### Cruscotto

La prima schermata: incasso del giorno (e il confronto con lo stesso giorno della settimana prima),
scontrini, scontrino medio, incasso del mese, gli ultimi 14 giorni, le ore di punta, i pagamenti,
gli articoli più venduti e lo stato delle casse. Si può guardare un giorno passato.
I colori del programma si cambiano in **Impostazioni → Aspetto → Stile**: valgono subito e solo su quel PC.

Se c'è qualcosa da sistemare (copia di sicurezza, fatture elettroniche) compare in alto un avviso con
il suo tasto: **Vai alle fatture** apre la scheda giusta, **Cosa fare** spiega i passi.

**Da fare**: ogni riga porta alla scheda giusta (carichi da approvare, fatture da controllare, prezzi
da rivedere, sottoscorta, etichette, resi da verificare, chiusure che non quadrano).

In alto lo **stato del server**: ultimo backup e ultima prova di ripristino. Una riga rossa va
segnalata subito a chi segue il server.

### Articoli

- A sinistra l'elenco (cerca per codice, descrizione o barcode), a destra la **scheda**: prezzo,
  costo, ricarico e margine, giacenza, ultimo carico. **Salva** (dischetto) per le modifiche;
  **Anagrafica…** per codice, reparto, barcode, fornitore. La linguetta **Vendite** della scheda mostra i pezzi
  venduti negli ultimi 12 mesi, venduto e guadagno di ogni anno e gli ultimi arrivi.
- **Movimenti**, **Storico prezzi**, **Etichetta** (mette l'articolo tra quelle da stampare).
- **Prezzi…**: ricalcolo in blocco dal ricarico per fornitore, reparto o categoria; si spuntano gli
  articoli e si applica. **Lascia i prezzi attuali** conferma un prezzo senza cambiarlo.
- La barra arancione **"N prezzi da rivedere"** compare quando un carico ha alzato il costo e il
  prezzo è rimasto sotto il ricarico voluto (o, per chi non ha un ricarico, sotto il guadagno di prima).
- **Controllo dati…**: articoli da sistemare (prezzo a zero, sotto costo, barcode sbagliati,
  doppioni, giacenze negative, fornitore mancante, merce ferma). Doppio clic apre l'articolo;
  **Esporta per Excel** per correggerli in blocco e reimportarli con **Importa…**.

### Magazzino

- **Fatture in entrata da controllare**: le fatture dei fornitori arrivano da sole dallo SDI (con Aruba *a mano*
  si importano dalla scheda Fatture, vedi sotto).
  **Controlla fattura…**: si abbinano le righe agli articoli, si correggono confezioni e quantità,
  poi **Approva e carica**. Solo allora le giacenze cambiano.
- **Carichi da approvare**: la merce ricevuta col palmare contro una fattura; si controlla e si
  approva (o si rifiuta con un motivo).
- **Carico merce…**: carico a mano con DDT.
- **Inventario…**: **Nuovo inventario** (tutto il negozio o alcuni reparti), poi si conta dalla
  gestione (codice o barcode, quantità, Invio) e dai palmari insieme. La tabella mostra contato,
  teorico, differenza e il suo valore al costo; **Solo gli articoli con una differenza** per
  ricontrollarli. **Chiudi e registra…** corregge le giacenze; con **Azzera gli articoli non
  contati** va a zero tutto quello che non è stato contato (inventario completo). **Rettifica un
  articolo…** corregge subito un solo articolo senza aprire un inventario.
- **Giacenze sotto zero**: se ce ne sono, in alto compare quante sono e **Conta e correggi…**. Si parte dai più
  venduti: si contano i pezzi, si scrive il numero, Invio e si passa al prossimo. Si può usare il lettore e
  smettere quando si vuole. **Rifai l'ultima** corregge un numero sbagliato.
- **Giacenze da file…** (conta da Excel).
- **Proposta d'ordine…**: per fornitore, quanto ordinare per coprire i prossimi giorni dalle vendite
  recenti, arrotondato ai colli e tolta la merce già ordinata. I giorni sono quelli di **«Si ordina
  ogni»** nella scheda del fornitore (14 se vuoto), oppure quelli scelti nella finestra. Le quantità si correggono a mano;
  **Crea ordini** (scheda Ordini), **Esporta per Excel** o **Stampa**.
- **Riepilogo dopo ogni carico**: per ogni articolo costo prima e dopo, prezzo, guadagno e prezzo
  proposto. In cima quelli **in perdita** e quelli con un **costo da controllare** (cambiato di oltre
  tre volte: spesso è il costo della confezione al posto del pezzo). Si spuntano le righe e si preme
  **Applica i prezzi nuovi**, oppure **Lascia i prezzi attuali**. Doppio clic su un carico in
  «Ultimi carichi» lo riapre. Senza un ricarico impostato il prezzo proposto tiene il guadagno di prima.

### Ordini

1. **Nuovo dalla proposta…**: si correggono le quantità e **Crea ordini** fa una bozza per fornitore.
2. Si fa l'ordine come di solito, a mano o sul portale del fornitore (**Stampa…** o **Esporta per
   Excel…** aiutano a copiarlo), poi **Segna come inviato…** dicendo come.
   Da lì la merce è "ordinata" e la proposta d'ordine non la propone di nuovo.
3. All'arrivo non serve fare niente in più: i carichi da quel fornitore (fattura approvata o carico dal
   palmare) riempiono la colonna **Arrivato**; **Manca** dice cosa non è arrivato.
4. **Chiudi (arrivato)** quando l'ordine è finito: quello che manca torna nella proposta.
   **Annulla ordine** per un ordine sbagliato.

### Promozioni

**Nuova promozione…**: nome, tipo e periodo, poi gli articoli (codice o barcode e Invio, oppure
**+ categoria** / **+ fornitore** per aggiungerli tutti). Quattro tipi:

- **Prezzo speciale** (es. 0,99 al pezzo);
- **Sconto in percentuale** (es. -20%);
- **Prendi N paghi M** (es. 3x2): gli articoli della promozione si possono mescolare, in regalo i
  pezzi meno cari;
- **N pezzi a € X** (es. 3 a 5,00), anche mescolati.

La colonna **Attenzione** avvisa degli articoli **sotto costo**, di quelli già in un'altra
promozione e delle offerte che non convengono. Le casse le applicano da sole dopo la
sincronizzazione (anche senza rete fino alla fine del periodo): sullo scontrino la riga è verde con
il nome della promozione, e il registratore stampa lo sconto con quel nome. **Sospendi** la ferma
(si può riattivare), **Elimina** la cancella; gli scontrini già fatti non cambiano.

Nell'elenco, per ogni promozione: **Scontrini**, **Pezzi venduti**, **Incasso** e **Sconti dati**
(resi già tolti), per capire se ha funzionato e quanto è costata.

### Etichette

**Passa i prodotti**: si legge un prodotto dopo l'altro col lettore (o si scrive il codice e Invio) e ognuno
prende il suo posto sul foglio A4, che si vede a destra mentre si riempie: `7 su 12`, poi **Foglio pieno**. Su
ogni etichetta: la descrizione su una riga, il prezzo grande, la data di stampa e il codice a barre col numero sopra
(senza un codice a barre valido, il codice del prodotto). Lo stesso prodotto passato due volte fa due copie; la **✕** lo toglie; a foglio pieno si continua su un
secondo. **Stampa** sceglie la stampante e poi chiede se le etichette sono uscite bene: con Sì l'elenco si
svuota. **Salva PDF…** per stamparle da un altro PC.

**Da rifare**: l'elenco delle etichette da ristampare (prezzi cambiati, richieste dal palmare o dalla scheda).

**Misure…**: si scrivono larghezza e altezza dell'etichetta in millimetri e il programma calcola quante ne stanno
sull'A4, le centra e adatta scritte, prezzo e codice a barre; si vede subito il foglio. Per i fogli adesivi con uno
spazio vuoto tra un'etichetta e l'altra si scrive anche quello. Le misure restano per la volta dopo. Sotto i 32 mm di
larghezza il codice a barre può essere troppo fitto per il lettore (il programma avvisa).

In basso, per tutte e due, il **foglio** (all'inizio **da scaffale**, 60×33 mm, 24 per foglio; poi **su misura** oppure A4 2×6 e 3×4 da 12, 3×8, 3×7, 4×10, 5×13, 2×7), le **linee per il
taglio** (da togliere coi fogli adesivi già tagliati) e **da quale posizione** partire per
riusare un foglio già in parte usato. In **Da rifare**: **Copie** per articolo, **Anteprima e stampa…** o
**Salva PDF…**, poi **Segna come stampate**. Prima di usare un foglio nuovo: **Pagina di prova…** stampa su carta normale
i contorni numerati del formato scelto (al 100%, senza "adatta alla pagina"); controluce sopra il foglio
adesivo si vede subito se il formato è giusto e se la stampante sposta la stampa.

### Altre schede

**Cerca** (la casella in alto, o **F3**): si scrive un nome, un codice, un barcode, un numero di fattura o di
scontrino (`42-8`), un importo (`12,50`) o una data (`12/03/2025`) e si sceglie dall'elenco. Invio apre il primo.

In **Vendite** ci sono anche **Confronto anni** (incassi mese per mese; l'anno in corso si confronta fino allo
stesso giorno) e **Merce ferma** (articoli in giacenza che non si vendono da 3, 6, 12 o 24 mesi, con il valore al costo).
**Guadagno** dice quanto resta nel periodo scelto (venduto senza IVA meno il costo della merce) per articolo,
reparto o mese, e quali articoli rendono poco. Affitto, stipendi e altre spese non ci sono; le vendite sui tasti
dei reparti e gli articoli senza costo restano fuori dal conto, con il totale scritto sopra. Per le vendite
importate da SystemApp vale il costo che l'articolo aveva all'importazione. Se un articolo risulta venduto sotto
costo, controllare che il suo costo sia quello di un pezzo e non della confezione intera.

**Vendite** (report), **Fatture** (emesse ai clienti), **Clienti**, **Fornitori**, **Chiusure**
(confronto con il registratore), **Resi da verificare**, **Operatori** (utenti: nome e ruolo; casse; *Elimina* per gli uni e le altre),
**Negozio** (dati per le fatture), **Palmare** (QR per collegare i palmari), **Impostazioni**.

### Fatture elettroniche con Aruba

In **Fatture** → **Collega le fatture…** un amministratore sceglie il servizio:

- **Aruba, da solo**: le fatture partono e arrivano senza fare niente. Serve un account Premium, o uno base con la
  delega a un Premium; si scrivono nome utente e password di Aruba.
- **Aruba, a mano**: basta l'account base. Il codice destinatario resta quello di Aruba.

Con *Aruba, a mano* compare il tasto **Aruba**:

1. scegliere la fattura → **Salva il file della fattura scelta…**;
2. **Apri il sito di Aruba**, usare **Carica fattura** (non *Importa*, che archivia soltanto fatture già inviate),
   ricontrollare i dati e inviarla, oppure salvarla tra le bozze;
3. **Segna: caricata sul sito**, e quando Aruba dà l'esito **Segna: consegnata** o **scartata**.

Se sul sito si trova un errore, correggerlo qui (Clienti o Negozio) e salvare di nuovo il file: così i due restano uguali.

**Scarica le fatture dei fornitori…**: si scaricano dal sito, e la finestra riconosce quelle che arrivano nella
cartella Download (anche dentro uno zip). Non importa niente da sola: **Vedi la fattura**, poi **Importa** o
**Scarta**. Quelle importate vanno in Magazzino, dove con **Controlla fattura…** si sistemano articoli, pezzi e
prezzi: giacenze e prezzi cambiano solo confermando il carico.

---

### Entrare e uscire

All'apertura la gestione chiede **chi sei**: si tocca il proprio nome e si entra, senza PIN. Funziona anche solo col tocco, sul PC della cassa. Un nome che non c'è si scrive con
*Altro nome…*; quando entra un amministratore l'elenco si completa da solo (i cassieri non ci sono: lavorano in cassa). *Esci / cambia utente* è in
basso a destra.

---

## 3. Il palmare

Si collega leggendo il **QR della scheda Palmare** della gestione, o con **Cerca il server** (il palmare dev'essere sul
Wi-Fi del negozio). Poi si **tocca il proprio nome**: niente PIN, e resta collegato anche dopo averlo spento. La prima
volta il nome si scrive; dopo compaiono da soli tutti quelli che possono usarlo. Per cambiare persona: le iniziali in
alto a destra > *Cambia persona*. Nel menu:

- **Cerca articolo**: legge un articolo, mostra prezzo e giacenza, richiede l'etichetta.
- **Inventario**: conta per reparto o per tutto il negozio; più palmari possono contare insieme
  lo stesso inventario. Alla chiusura le giacenze diventano quelle contate (vedi sotto).
- **Ricevimento merce**: si spunta la merce arrivata contro la fattura del fornitore; il carico va
  poi **approvato in gestione**.
- **Carico merce**: carico diretto con DDT, anche di articoli nuovi creati sul momento.
- **Etichette**: i cartellini da ristampare.

Senza Wi-Fi il palmare continua a contare e spuntare: invia tutto quando la rete torna.

### Rifare la conta di tutto il negozio (ripartire da zero)

Le giacenze vecchie **non si azzerano prima**: lo fa la chiusura della conta, tutto insieme e senza lasciare buchi.

1. Fare la **copia dei dati** e finire o eliminare i carichi ancora da approvare in gestione: approvati dopo, si
   aggiungerebbero alla merce già contata.
2. Sul palmare, un amministratore o responsabile: **Inventario > Inizia una conta > Tutto il negozio**.
3. Gli altri palmari la vedono in **Inventario** e premono *Partecipa*: è una conta sola, ognuno va dove vuole. Leggere il codice, scrivere quanti sono, *Conta*. Tre scatole da 12 si
   scrivono `3×12`. Se l'articolo è **già contato** il palmare lo dice: *Aggiungi* se sono altri pezzi, *In tutto sono
   questi* per correggere. Un codice che il gestionale non conosce si crea subito, o si lascia fra i *Codici da sistemare*.
   Dal computer si partecipa alla stessa conta con la pistola: **Gestione > Magazzino > Inventario…**, leggere il
   codice, scrivere quanti sono, Invio. Con *Ogni lettura conta 1 pezzo* si passa la pistola su ogni pezzo senza
   tornare alla tastiera. I codici non trovati restano scritti nella finestra finché non si sistemano.
4. Alla fine **Controlla e chiudi**: *Non contati* mostra cosa manca ancora. Quando è tutto a posto, **Abbiamo contato
   tutto: azzera il resto**. Gli articoli contati prendono la quantità contata, tutti gli altri vanno a **zero**.

La conta può durare più giorni e il negozio può restare aperto: le vendite fatte dopo aver contato un articolo si
tolgono da sole. Dopo la chiusura non si torna indietro: si corregge contando di nuovo.

---

## 4. Se qualcosa non va

| Problema | Cosa fare |
|---|---|
| In cassa "Articolo non trovato" ma in gestione c'è | aspettare la sincronizzazione (pochi minuti) o controllare che la cassa sia collegata (Impostazioni) |
| "N operazioni da inviare" che non scende | il server non risponde: la cassa continua a vendere; avvisare chi segue il server |
| Operazioni **RIFIUTATE** (in rosso) | scheda Vendite della cassa: il server ha rifiutato i dati, avvisare il responsabile |
| Registratore non disponibile | controllare che sia acceso e in rete, poi Impostazioni > Prova il registratore |
| "Esito incerto: non si sa se lo scontrino è uscito" | il registratore ha smesso di rispondere a metà scontrino. **Non chiudere la cassa** e non cambiare lo scontrino: controllare che il registratore sia acceso e in rete, poi ripetere il pagamento. Se lo scontrino era già uscito la cassa lo ritrova e non lo stampa due volte; se non era uscito lo stampa adesso |
| Riga rossa nello stato del server (Cruscotto) | backup non riuscito o vecchio: avvisare subito chi segue il server |
| In basso a sinistra in cassa **REGISTRATORE IN ADDESTRAMENTO** | il registratore è in prova: gli scontrini non sono fiscali, non vendere; far rimettere il registratore in servizio |
| In basso a sinistra in cassa **SIMULATORE: NON esce nessuno scontrino** | la cassa non è collegata a nessun registratore (postazione di prova): non vendere; impostare l'indirizzo del registratore in Impostazioni e riavviare la cassa |
| "Scontrino emesso ma vendita NON salvata" (o reso, annullo, chiusura) | lo scontrino è valido e va dato al cliente; la cassa ha messo i dati da parte (cartella `non-salvate` accanto all'archivio) e li recupera da sola al prossimo avvio: chiudere e riaprire la cassa appena possibile e avvisare il responsabile |
| "Cassa già aperta" all'avvio | la cassa è già in funzione su quel PC (magari ridotta a icona): usare quella finestra |
| Serve sapere cosa è successo in cassa in un certo giorno | il giornale della cassa è anche su disco: cartella `giornale` accanto all'archivio (percorso in Impostazioni), un file al giorno per 90 giorni; gli scambi col registratore sono nella cartella `registratore` |
