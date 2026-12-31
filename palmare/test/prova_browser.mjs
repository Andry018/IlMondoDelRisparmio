// Prova del palmare in Chrome senza finestra (schermo da palmare 412×915), via DevTools
// Protocol con il WebSocket di Node (nessuna dipendenza). Lanciato da prova_palmare.ps1.
//   node prova_browser.mjs <url app> <cartella screenshot> <percorso chrome>
import { spawn } from "node:child_process";
import { mkdirSync, mkdtempSync, writeFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const [URL_APP, CARTELLA, CHROME] = process.argv.slice(2);
mkdirSync(CARTELLA, { recursive: true });
const PORTA = 9333;
const profilo = mkdtempSync(join(tmpdir(), "mdr-chrome-"));
const chrome = spawn(CHROME, ["--headless=new", `--remote-debugging-port=${PORTA}`, `--user-data-dir=${profilo}`,
                              "--no-first-run", "--no-default-browser-check", "--lang=it-IT", "about:blank"],
                     { stdio: "ignore" });

const pausa = (ms) => new Promise((r) => setTimeout(r, ms));
let ws, prossimoId = 0;
const inAttesa = new Map();
const passi = [];

async function collega() {
    for (let i = 0; i < 150; i++) {   // fino a 30 secondi: al primo avvio Chrome può essere lento
        try {
            const pagine = await (await fetch(`http://127.0.0.1:${PORTA}/json/list`)).json();
            const p = pagine.find((x) => x.type === "page");
            if (p) {
                ws = new WebSocket(p.webSocketDebuggerUrl);
                await new Promise((r, e) => { ws.onopen = r; ws.onerror = e; });
                ws.onmessage = (m) => {
                    const d = JSON.parse(m.data);
                    if (d.id && inAttesa.has(d.id)) { inAttesa.get(d.id)(d); inAttesa.delete(d.id); }
                    if (d.method === "Runtime.exceptionThrown") {
                        passi.push(`   ECCEZIONE JS: ${d.params.exceptionDetails.exception?.description || d.params.exceptionDetails.text}`);
                    }
                    if (d.method === "Page.javascriptDialogOpening") {
                        passi.push(`   dialogo: ${d.params.message.replace(/\n/g, " | ")}`);
                        cdp("Page.handleJavaScriptDialog", { accept: true });
                    }
                };
                return;
            }
        } catch { /* Chrome non ancora pronto */ }
        await pausa(200);
    }
    throw new Error("Chrome non risponde");
}

function cdp(metodo, params = {}) {
    const id = ++prossimoId;
    ws.send(JSON.stringify({ id, method: metodo, params }));
    return new Promise((r) => inAttesa.set(id, r));
}

async function js(espressione) {
    const r = await cdp("Runtime.evaluate", { expression: espressione, awaitPromise: true, returnByValue: true });
    if (r.result.exceptionDetails) throw new Error(`JS: ${r.result.exceptionDetails.exception?.description || espressione}`);
    return r.result.result.value;
}

async function attendi(condizione, descrizione, ms = 8000) {
    const fine = Date.now() + ms;
    while (Date.now() < fine) {
        if (await js(`Boolean(${condizione})`)) return;
        await pausa(100);
    }
    throw new Error(`Timeout: ${descrizione}`);
}

let n = 0;
async function foto(nome) {
    await pausa(250);
    const r = await cdp("Page.captureScreenshot", { format: "png", captureBeyondViewport: false });
    const file = join(CARTELLA, `${String(++n).padStart(2, "0")}-${nome}.png`);
    writeFileSync(file, Buffer.from(r.result.data, "base64"));
}

// Simula il lettore integrato: scrive il codice nel campo e preme Invio.
async function leggi(codice) {
    await js(`(() => { const i = document.querySelector("input.codice"); i.value = ${JSON.stringify(codice)};
                       i.form.requestSubmit(); })()`);
}
async function quantitaE(valore) {
    await attendi(`document.querySelector("#qta-valore")`, "tastierino quantità");
    await js(`(() => { document.querySelector("#qta-valore").value = ${JSON.stringify(valore)};
                       document.querySelector("#qta-ok").click(); })()`);
}
const testoAvviso = () => js(`document.querySelector("#avviso").hidden ? "" : document.querySelector("#avviso").textContent`);
async function attendiAvviso(parte) {
    await attendi(`!document.querySelector("#avviso").hidden && document.querySelector("#avviso").textContent.includes(${JSON.stringify(parte)})`,
                  `avviso "${parte}"`);
    passi.push(` ✔ avviso: ${await testoAvviso()}`);
    await js(`document.querySelector("#avviso").hidden = true`);
}
const clic = (sel) => js(`document.querySelector(${JSON.stringify(sel)}).click()`);
const clicTesto = (sel, testo) => js(`[...document.querySelectorAll(${JSON.stringify(sel)})].find((e) => e.textContent.includes(${JSON.stringify(testo)})).click()`);
// La prima volta il nome si scrive, poi si tocca
async function accedi(nome) {
    await attendi(`document.querySelector("#login")`, "schermata di accesso");
    if (await js(`Boolean(document.querySelector(".nome"))`)) await clicTesto(".nome", nome);
    else await js(`(() => { const f = document.querySelector("#login"); f.elements.nome.value = ${JSON.stringify(nome)}; f.requestSubmit(); })()`);
    await attendi(`document.querySelector(".tessera")`, "menu dopo l'accesso");
    passi.push(` ✔ accesso come ${nome}`);
}
// Torna al menu (tasto menu dalle schermate interne, Indietro dalla prima di una funzione) e apre la funzione
async function vai(funzione) {
    await js(`(() => { const visibile = (s) => getComputedStyle(document.querySelector(s)).display !== "none";
                       if (document.querySelector(".tessera")) return;
                       if (visibile("#menu")) document.querySelector("#menu").click();
                       else document.querySelector("#indietro").click(); })()`);
    await attendi(`document.querySelector('[data-tab="${funzione}"]')`, `menu per ${funzione}`);
    await clic(`[data-tab="${funzione}"]`);
}

async function partecipa() {
    await attendi(`document.querySelector("[data-partecipa]")`, "conta aperta");
    await clic("[data-partecipa]");
    await attendi(`document.querySelector("#uno")`, "schermata della conta");
}

let esito = 0;
try {
    await collega();
    await cdp("Page.enable");
    await cdp("Runtime.enable");
    await cdp("Network.enable");
    await cdp("Emulation.setDeviceMetricsOverride", { width: 412, height: 915, deviceScaleFactor: 2, mobile: true });
    // Tiene traccia di tutti gli avvisi mostrati, per capire un errore anche se l'avviso è già sparito.
    // confirm/alert: rispondono OK e registrano il messaggio. Con i dialoghi veri, Chrome senza
    // finestra a volte li chiude con "Annulla" prima della risposta via DevTools.
    await cdp("Page.addScriptToEvaluateOnNewDocument", { source: `
        window.__dialoghi = [];
        window.confirm = (m) => { window.__dialoghi.push(String(m)); return true; };
        window.alert = (m) => { window.__dialoghi.push(String(m)); };
        window.__avvisi = [];
        document.addEventListener("DOMContentLoaded", () => {
            const el = document.querySelector("#avviso");
            new MutationObserver(() => { if (!el.hidden) window.__avvisi.push(el.textContent); })
                .observe(el, { attributes: true, childList: true, characterData: true, subtree: true });
        });` });
    await cdp("Page.navigate", { url: URL_APP });

    // Accesso: nome che non c'è, poi quello giusto. Nessun PIN da nessuna parte
    await attendi(`document.querySelector("#login")`, "schermata di accesso");
    await foto("accesso");
    // Schermata Server: solo indirizzo (e QR), niente token; la chiave a mano è nascosta
    await clic("#vai-imp");
    await attendi(`document.querySelector("#imp")`, "schermata server");
    if (await js(`Boolean(document.querySelector('#imp [name="token"]'))`)) throw new Error("campo token ancora visibile");
    if (await js(`document.querySelector("#imp details").open`)) throw new Error("chiave a mano aperta");
    await foto("server");
    await clic("#annulla-imp");
    await attendi(`document.querySelector("#login")`, "di nuovo l'accesso");
    if (await js(`Boolean(document.querySelector('input[type="password"]')) || /pin|password/i.test(document.body.innerText)`)) throw new Error("si chiede ancora un PIN");
    await js(`(() => { const f = document.querySelector("#login"); f.elements.nome.value = "Nessuno"; f.requestSubmit(); })()`);
    await attendiAvviso("Nessun utente si chiama così");
    await accedi("Marco");
    if (await js(`getComputedStyle(document.querySelector("#indietro")).display !== "none"`)) {
        throw new Error("freccia Indietro visibile sul menu");
    }
    passi.push(` ✔ menu: ${await js(`[...document.querySelectorAll(".tessera b")].map((b) => b.textContent.trim()).join(", ")`)}`);
    await attendi(`!document.querySelector('[data-tab="ricevimento"] .contatore').hidden`, "contatore delle fatture da ricevere");
    await foto("menu");

    // Inventario
    await vai("inventario");
    // La conta l'ha aperta un'altra persona: si vede e si partecipa
    await attendi(`document.querySelector("[data-partecipa]") && document.body.innerText.includes("Aperta da Laura")`, "conta aperta da un'altra persona");
    await foto("conte-aperte");
    await partecipa();
    await leggi("8001111000017");
    await attendi(`document.querySelector("#qta-valore")`, "tastierino quantità");
    await js(`["1", "2"].forEach((t) => document.querySelector('[data-t="' + t + '"]').click())`);
    if (!(await js(`document.querySelector("#qta-ok").textContent`)).includes("Conta 12 pz")) throw new Error("il tasto non dice quanti sono");
    await foto("tastierino-quantita");
    await clic("#qta-ok");
    await attendiAvviso("totale 12 pz");
    // Riletto: si vede che è già contato; con 2×6 "in tutto sono questi" resta 12, non 24
    await leggi("8001111000017");
    await attendi(`document.querySelector(".gia-contato")?.textContent.includes("12 pz · Marco")`, "già contato, e da chi");
    await js(`["2", "×", "6"].forEach((t) => document.querySelector('[data-t="' + t + '"]').click())`);
    await foto("gia-contato");
    // Un codice letto col tastierino aperto non diventa una quantità
    await js(`(() => { const c = document.querySelector("#qta-valore"); const prima = c.value;
                       c.dispatchEvent(new KeyboardEvent("keydown", { key: "8", bubbles: true })); c.value = prima + "80022220"; })()`);
    await clic("#qta-ok");
    await attendiAvviso("Prima conferma la quantità");
    if (await js(`document.querySelector("#qta-valore").value`) !== "2×6") throw new Error("la quantità scritta è andata persa");
    await clic("#qta-tutto");
    await attendiAvviso("corretto, in tutto 12 pz");
    passi.push(" ✔ già contato: avviso, correzione e codice letto per sbaglio");
    await leggi("spugne");                       // ricerca per descrizione, un solo risultato
    await quantitaE("7");
    await attendiAvviso("totale 7 pz");
    await clic("#uno");                          // ogni lettura conta 1 pezzo
    await leggi("8002222000024");
    await attendiAvviso("totale 8 pz");
    await foto("inventario");
    await leggi("8004444000048");                // pasta: reparto 2, fuori dall'inventario
    await attendiAvviso("fuori dai reparti");
    passi.push(" ✔ articolo fuori perimetro rifiutato");
    await clic("#uno");
    // Codice sconosciuto: "Dopo" lo tiene da parte, poi si crea e si conta
    await leggi("8009990000012");
    await attendi(`document.querySelector("#conferma-si")`, "codice nuovo");
    await foto("codice-nuovo");
    await clic('[data-r="no"]');
    await attendi(`document.querySelector("[data-riprova]")`, "codice da sistemare");
    await foto("codici-da-sistemare");
    await clic("[data-riprova]");
    await attendi(`document.querySelector("#conferma-si")`, "codice nuovo");
    await clic("#conferma-si");
    await attendi(`document.querySelector("#nuovo-art")`, "articolo nuovo");
    await js(`(() => { const f = document.querySelector("#nuovo-art"); f.descrizione.value = "Secchio 10 litri";
                       f.prezzo.value = "3,90"; f.reparto.value = "1"; f.requestSubmit(); })()`);
    await attendiAvviso("Creato SECCHIO");
    await quantitaE("4");
    await attendiAvviso("totale 4 pz");
    await attendi(`!document.querySelector("[data-riprova]")`, "niente più da sistemare");
    passi.push(" ✔ codice sconosciuto messo da parte, creato e contato");

    // Senza Wi-Fi: l'articolo si trova nell'archivio del palmare e la conta resta in coda
    await attendi(`new Promise((ok) => { const r = indexedDB.open("mdr-palmare"); r.onsuccess = () => {
        const q = r.result.transaction("articoli").objectStore("articoli").count(); q.onsuccess = () => ok(q.result >= 4); };
        r.onerror = () => ok(false); })`, "archivio articoli scaricato", 15000);
    passi.push(" ✔ archivio articoli scaricato nel palmare");

    // Il problema di prima: riaprendo l'app, o con la sessione non più buona, richiedeva l'accesso
    await js(`fetch("/prova/dimentica", { method: "POST" })`);
    await cdp("Page.reload");
    await pausa(300);
    await attendi(`document.querySelector(".tessera")`, "menu senza rifare l'accesso");
    await vai("inventario");
    await partecipa();
    await attendi(`document.querySelectorAll(".riga-elenco.conta").length >= 4`, "conte di prima ancora lì");
    passi.push(" ✔ app riaperta con la sessione scaduta: rientra da sola, le conte si vedono");
    await cdp("Network.emulateNetworkConditions", { offline: true, latency: 0, downloadThroughput: -1, uploadThroughput: -1 });
    await leggi("8002222000024");
    await quantitaE("2");
    await attendiAvviso("Senza rete: conta in coda");
    await attendi(`!document.querySelector("#coda").hidden && document.querySelector("#rete").classList.contains("ko")`, "coda e rete assente");
    await leggi("8005555000055");                 // senza rete non si sa se esiste: da parte
    await attendiAvviso("fra i codici da sistemare");
    await foto("inventario-senza-rete");
    await clic("[data-via]");
    await attendi(`document.querySelector("#conferma-si")`, "togli il codice");
    await clic("#conferma-si");
    passi.push(" ✔ senza rete: articolo trovato nell'archivio, conta in coda");
    await cdp("Network.emulateNetworkConditions", { offline: false, latency: 0, downloadThroughput: -1, uploadThroughput: -1 });
    await attendi(`document.querySelector("#coda").hidden`, "coda svuotata al ritorno della rete", 30000);
    passi.push(" ✔ conta inviata al ritorno della rete");

    await clic("#riepilogo");
    await attendi(`document.querySelectorAll("[data-articolo]").length === 3`, "riepilogo con 3 articoli");
    await attendi(`document.querySelector("#rete").classList.contains("ok")`, "rete di nuovo verde");
    await foto("riepilogo-inventario");
    if (await js(`Boolean(document.querySelector("#chiudi-tutto"))`)) throw new Error("il magazziniere vede la chiusura");
    await clic("[data-articolo]");
    await attendi(`document.querySelector("[data-togli-conta]")`, "conte dell'articolo");
    await foto("conte-articolo");
    await clic("#chiudi-conte");

    // Prezzi + richiesta etichetta
    await vai("prezzi");
    await leggi("8004444000048");
    await attendi(`document.querySelector(".prezzo")`, "scheda prezzo");
    await pausa(800);   // il tempo che una schermata lasciata a metà caricamento finisca
    if (await js(`Boolean(document.querySelector("#uno"))`)) throw new Error("pezzi dell'inventario nella scheda prezzi");
    passi.push(" ✔ nessun residuo della schermata precedente");
    await foto("prezzi");
    await clic("#etichetta");
    await attendiAvviso("Etichetta richiesta");

    // Ricevimento merce
    await vai("ricevimento");
    await attendi(`document.querySelector(".riga-elenco.toccabile")`, "fatture da ricevere");
    await foto("ricevimento-fatture");
    await clic(".riga-elenco.toccabile");
    await attendi(`document.querySelector("#carica")`, "stato ricevimento");
    await leggi("8001111000017");
    await quantitaE("12");
    await attendiAvviso("arrivati 12 pz");
    await leggi("8002222000024");
    await quantitaE("20");
    await attendiAvviso("arrivati 20 pz");
    await attendi(`document.querySelector("#carica")`, "tabella aggiornata");
    await foto("ricevimento-spunte");
    await clic("#carica");
    await attendi(`document.querySelector("#conferma-si")`, "conferma del carico");
    await foto("conferma-carico");
    await clic("#conferma-si");
    await attendiAvviso("Inviato per l'approvazione");
    passi.push(" ✔ ricevimento inviato per l'approvazione");

    // Carico senza fattura: un articolo nuovo creato al volo e uno già in anagrafica
    await vai("carico");
    await attendi(`document.querySelector("#car-fornitore")`, "scheda carico");
    await js(`(() => { const s = document.querySelector("#car-fornitore");
                       s.value = [...s.options].find((o) => o.textContent.includes("Grossista")).value;
                       s.dispatchEvent(new Event("change"));
                       document.querySelector("#car-doc").value = "DDT 77"; document.querySelector("#car-doc").dispatchEvent(new Event("change")); })()`);
    await leggi("8007770000011");
    await attendi(`document.querySelector("#nuovo-art")`, "articolo nuovo");
    await js(`(() => { const f = document.querySelector("#nuovo-art"); f.descrizione.value = "Borraccia termica 500 ml";
                       f.prezzo.value = "12,90"; f.costo.value = "6,10"; })()`);
    await foto("carico-articolo-nuovo");
    await js(`document.querySelector("#nuovo-art").requestSubmit()`);
    await attendiAvviso("Creato BORRACCIA");
    await quantitaE("5");
    await attendiAvviso("5 pz da caricare");
    await leggi("8004444000048");
    await quantitaE("10");
    await attendiAvviso("10 pz da caricare");
    await attendi(`document.querySelector("#car-carica")`, "elenco da caricare");
    await foto("carico-elenco");
    await clic("#car-carica");
    await attendi(`document.querySelector("#conferma-si")`, "conferma carico");
    await clic("#conferma-si");
    await attendiAvviso("Merce caricata: 2 articoli");
    passi.push(" ✔ carico dal palmare con articolo nuovo");

    await vai("etichette");
    await attendi(`document.querySelector(".elenco") || document.querySelector(".vuoto")`, "etichette");
    await foto("etichette");

    // Profilo, uscita; il responsabile chiude l'inventario
    await clic("#profilo");
    await attendi(`document.querySelector("#esci")`, "profilo");
    await pausa(300);
    await foto("profilo");
    await clic("#esci");
    await attendi(`document.querySelectorAll(".nome").length === 2`, "nomi da toccare");
    await foto("accesso-nomi");
    await accedi("Laura");
    await vai("inventario");
    await partecipa();
    await clic("#riepilogo");
    await attendi(`document.querySelector("#chiudi-parte")`, "tasto chiudi");
    await clic("#chiudi-parte");
    await attendi(`document.querySelector("#conferma-si")`, "conferma chiusura");
    await clic("#conferma-si");
    await attendi(`document.querySelector("#fatto")`, "esito chiusura");
    await foto("inventario-chiuso");
    passi.push(` ✔ inventario chiuso dal responsabile: ${await js(`document.querySelector("#foglio").innerText.replace(/\s+/g, " ")`)}`);
    await clic("#fatto");
    await vai("prezzi");
    await leggi("8002222000024");
    await attendi(`document.querySelector(".dato b")?.textContent.trim() === "10 pz"`, "spugne: 7 + 1 + 2 contate");
    passi.push(" ✔ giacenza uguale alla conta");

    // Capodanno: si riparte da zero in tutto il negozio. Contato un articolo solo, il resto va a zero
    await vai("inventario");
    await attendi(`document.querySelector("#apri-inventario")`, "nessuna conta aperta");
    await clic("#apri-inventario");
    await attendi(`document.querySelector("#apri")`, "nuova conta");
    await foto("inizia-conta");
    await js(`document.querySelector("#apri").requestSubmit()`);
    await attendiAvviso("Conta iniziata");
    await partecipa();
    await leggi("8001111000017");
    await quantitaE("5");
    await attendiAvviso("totale 5 pz");
    await clic("#riepilogo");
    await attendi(`document.querySelector('[data-elenco="mancanti"]')`, "riepilogo della conta");
    await clic('[data-elenco="mancanti"]');
    await foto("non-contati");
    await clic("#chiudi-tutto");
    await attendi(`document.querySelector("#conferma-spunta")`, "conferma con la spunta");
    if (!await js(`document.querySelector("#conferma-si").disabled`)) throw new Error("si azzera senza la spunta");
    await clic("#conferma-spunta");
    await foto("conferma-azzeramento");
    await clic("#conferma-si");
    await attendi(`document.querySelector("#fatto")`, "esito della conta completa");
    await foto("conta-chiusa");
    passi.push(` ✔ conta completa: ${await js(`document.querySelector("#foglio").innerText.replace(/\\s+/g, " ")`)}`);
    await clic("#fatto");
} catch (e) {
    esito = 1;
    passi.push(` ✖ ${e.message}`);
    try { passi.push(`   ultimi avvisi: ${JSON.stringify((await js("window.__avvisi")).slice(-3))}`); } catch { /* niente */ }
    try { await foto("errore"); } catch { /* niente */ }
} finally {
    try {
        for (const m of await js("window.__dialoghi")) passi.push(`   dialogo: ${m.replace(/\n/g, " | ")}`);
    } catch { /* niente */ }
    console.log(passi.join("\n"));
    try { ws?.close(); } catch { /* niente */ }
    chrome.kill();
    await pausa(500);
    try { rmSync(profilo, { recursive: true, force: true }); } catch { /* Chrome può tenere file aperti */ }
    process.exit(esito);
}
