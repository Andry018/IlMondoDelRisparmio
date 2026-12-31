// Palmare del negozio: inventario, prezzi, ricevimento merce, etichette.
// Gira nell'APK Android (Capacitor) e, uguale, nel browser (infra/palmare).
// Il lettore di codici integrato "scrive" il codice e preme Invio: il campo del lettore è
// sempre pronto a riceverlo.

import { Server, ErroreServer, cercaServer, chiaveDalServer, indirizzoServer, retiDaProvare } from "./api.js";
import { Coda } from "./coda.js";
import { ArchivioArticoli } from "./archivio.js";
import { icona } from "./icone.js";
import { euro, millesimiDaTesto, nuovoId, quantita, quantitaDaTesto, testoDaMillesimi } from "./numeri.js";
import { GestoreAggiornamenti, leggiConfigurazione } from "./aggiornamenti.js";
import { VERSIONE } from "./versione.js";

const server = new Server();
const aggiornamenti = new GestoreAggiornamenti({ plugin: window.Capacitor?.Plugins });
const coda = new Coda(server);
const archivio = new ArchivioArticoli();
const stato = { ruolo: null, nome: "", scheda: null, storia: [] };

const $ = (sel, radice = document) => radice.querySelector(sel);
// Ogni schermata disegna in un contenitore nuovo: una schermata lasciata mentre carica dati
// scrive in un contenitore staccato e non si vede. Le schermate asincrone controllano attiva().
let vista = document.createElement("div");
const attiva = (radice) => radice.isConnected;

// ---------------------------------------------------------------------------------------
// Utilità
// ---------------------------------------------------------------------------------------
function esc(v) {
    return String(v ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}

function html(stringa) {
    const t = document.createElement("template");
    t.innerHTML = stringa.trim();
    return t.content;
}

function puo(...ruoli) { return ruoli.includes(stato.ruolo); }

// Segnale sonoro come i terminali di magazzino: si sente anche col palmare in tasca o in mezzo al
// rumore. Acuto e breve = ok, due toni bassi = errore. Senza audio (browser, permessi) niente.
let contestoAudio = null;
function suono(tipo) {
    try {
        contestoAudio ??= new (window.AudioContext || window.webkitAudioContext)();
        const toni = tipo === "ok" ? [[1760, 0, 0.07]] : [[330, 0, 0.14], [262, 0.18, 0.2]];
        for (const [frequenza, inizio, durata] of toni) {
            const o = contestoAudio.createOscillator();
            const g = contestoAudio.createGain();
            o.type = "square";
            o.frequency.value = frequenza;
            g.gain.value = 0.08;
            o.connect(g).connect(contestoAudio.destination);
            const t = contestoAudio.currentTime + inizio;
            o.start(t);
            o.stop(t + durata);
        }
    } catch { /* niente audio */ }
}

// Il bordo della barra del lettore si accende verde o rosso per un momento: si vede con la coda
// dell'occhio mentre si leggono i codici uno dopo l'altro
function lampeggiaLettore(tipo) {
    document.querySelectorAll(".lettore").forEach((l) => {
        l.classList.remove("letto-ok", "letto-ko");
        void l.offsetWidth;   // riparte l'animazione anche con due letture di fila
        l.classList.add(tipo === "ok" ? "letto-ok" : "letto-ko");
    });
}

let timerAvviso;
function avviso(testo, tipo = "ok") {
    suono(tipo === "ok" ? "ok" : "errore");
    lampeggiaLettore(tipo);
    const el = $("#avviso");
    const simbolo = tipo === "ok" ? "ok" : tipo === "attenzione" ? "info" : "attenzione";
    el.innerHTML = `${icona(simbolo)}<span>${esc(testo)}</span>`;
    el.className = tipo === "ok" ? "" : tipo;
    el.hidden = false;
    clearTimeout(timerAvviso);
    timerAvviso = setTimeout(() => { el.hidden = true; }, tipo === "ok" ? 2000 : 4500);
    if (navigator.vibrate) navigator.vibrate(tipo === "ok" ? 35 : [90, 60, 90]);
}

function errore(e) {
    if (e instanceof ErroreServer && e.stato === 401 && !server.collegato) {
        avviso("Tocca di nuovo il tuo nome", "errore");
        mostraAccesso();
        return;
    }
    avviso(e.message || String(e), "errore");
}

function segnaRete(ok) {
    const b = $("#rete");
    b.className = "tasto-icona " + (ok ? "ok" : "ko");
    b.innerHTML = icona(ok ? "nuvola" : "nuvola-off");
    b.title = ok ? "Collegato al server" : "Server non raggiungibile";
    b.setAttribute("aria-label", b.title);
}
server.alCambioRete = segnaRete;

function aggiornaBarra() {
    const n = coda.inAttesa, r = coda.rifiutate.length;
    const chip = $("#coda");
    chip.hidden = n === 0 && r === 0;
    chip.textContent = r ? `${n} in coda · ${r} da vedere` : `${n} in coda`;
    $("#indietro").hidden = stato.storia.length === 0;
    // Dalle schermate interne (dettaglio, riepilogo) un tocco riporta al menu
    $("#menu").hidden = stato.storia.length < 2;
}

function titolo(t, sotto = "") {
    $("#titolo").textContent = t;
    $("#sottotitolo").textContent = sotto;
    document.title = `${t} – Palmare`;
}

const caricamento = () => html(`<div class="caricamento"><div class="ruota"></div></div>`);

function vuoto(nomeIcona, testo, dettaglio = "") {
    return html(`<div class="vuoto">${icona(nomeIcona)}<h3>${esc(testo)}</h3>${dettaglio ? `<p>${dettaglio}</p>` : ""}</div>`);
}

// ---------------------------------------------------------------------------------------
// Navigazione: schede in basso, sotto-schermate con il tasto Indietro
// ---------------------------------------------------------------------------------------
let vistaCorrente = null;
function disegna(voce) {
    vistaCorrente = voce;
    vista = document.createElement("div");
    $("#vista").replaceChildren(vista);
    window.scrollTo(0, 0);
    voce[0](...voce[1]);
    // Il lettore in basso è fisso: la pagina lascia spazio perché non copra l'ultima riga.
    document.body.classList.toggle("con-lettore", !!vista.querySelector(".lettore"));
    aggiornaBarra();
}
function mostra(fn, ...argomenti) {
    if (vistaCorrente) stato.storia.push(vistaCorrente);
    disegna([fn, argomenti]);
}
// La stessa schermata con i dati di adesso, senza toccare la strada per tornare indietro
function ridisegna() { disegna(vistaCorrente); }
function indietro() {
    const prec = stato.storia.pop();
    if (prec) disegna(prec);
}
$("#indietro").innerHTML = icona("indietro");
$("#indietro").addEventListener("click", indietro);
$("#profilo").innerHTML = icona("utente");
$("#profilo").addEventListener("click", () => apriProfilo());
$("#rete").addEventListener("click", () => apriProfilo());
// Tasto Indietro di Android (APK): chiude il pannello aperto, poi torna alla schermata
// precedente; sulla scheda principale manda l'app in secondo piano invece di chiuderla.
const pluginApp = window.Capacitor?.Plugins?.App;
if (pluginApp) {
    pluginApp.addListener("backButton", () => {
        if (!$("#fotocamera").hidden) $("#chiudi-fotocamera").click();
        else if (!$("#foglio").hidden) chiudiFoglio();
        else if (stato.storia.length) indietro();
        else pluginApp.minimizeApp();   // sul menu: l'app va in secondo piano, non si chiude
    });
}

// Funzioni del palmare: menu a riquadri come i terminali di magazzino (un tocco, guanti compresi).
// contatore: quante cose aspettano (fatture da ricevere, etichette...), letto quando si apre il menu.
const SCHEDE = [
    { id: "prezzi", nome: "Cerca articolo", descrizione: "Prezzo, giacenza, etichetta", icona: "cerca", ruoli: null,
      vista: () => vistaPrezzi },
    { id: "inventario", nome: "Inventario", descrizione: "Conta la merce", icona: "inventario",
      ruoli: ["amministratore", "responsabile", "magazziniere"], vista: () => vistaInventario,
      contatore: async () => {
          const [inv] = await server.leggi("v_inventari?stato=eq.aperto&select=descrizione,articoli_contati&limit=1");
          return inv ? { testo: "in corso", nota: inv.descrizione } : null;
      } },
    { id: "ricevimento", nome: "Ricevimento", descrizione: "Spunta la merce delle fatture", icona: "camion",
      ruoli: ["amministratore", "responsabile", "magazziniere"], vista: () => vistaRicevimenti,
      contatore: async () => {
          const n = (await server.leggi("v_fatture_passive_da_caricare?xml_scaricato=is.true&select=id&limit=99")).length;
          return n ? { testo: String(n), nota: n === 1 ? "fattura da ricevere" : "fatture da ricevere" } : null;
      } },
    { id: "carico", nome: "Carico", descrizione: "Merce senza fattura", icona: "scatola",
      ruoli: ["amministratore", "responsabile", "magazziniere"], vista: () => vistaCarico },
    { id: "etichette", nome: "Etichette", descrizione: "Da stampare", icona: "etichetta", ruoli: null,
      vista: () => vistaEtichette,
      contatore: async () => {
          const n = (await server.leggi("v_etichette_da_stampare?select=articolo_id&limit=99")).length;
          return n ? { testo: String(n), nota: "da stampare" } : null;
      } },
];

function schedePermesse() { return SCHEDE.filter((s) => !s.ruoli || s.ruoli.includes(stato.ruolo)); }

// Una funzione si apre dal menu: Indietro (o il tasto Android) torna al menu
function mostraScheda(id) {
    const s = schedePermesse().find((x) => x.id === id) || schedePermesse()[0];
    stato.scheda = s.id;
    stato.storia = [[vistaMenu, []]];
    vistaCorrente = null;
    disegna([s.vista(), []]);
}

function tornaAlMenu() {
    stato.storia = [];
    stato.scheda = null;
    disegna([vistaMenu, []]);
}
$("#menu").innerHTML = icona("menu");
$("#menu").addEventListener("click", tornaAlMenu);

// Solo lettere e cifre: "Marco (magazzino)" dà "MM", non "M(".
const inizialiOperatore = () => iniziali(stato.nome);

// Nella barra il profilo mostra le iniziali dell'operatore, non una figura anonima.
function aggiornaAvatar() {
    const b = $("#profilo");
    const iniziali = inizialiOperatore();
    b.innerHTML = iniziali ? `<span class="avatar">${esc(iniziali)}</span>` : icona("utente");
    b.title = stato.nome ? `${stato.nome}${stato.ruolo ? ` · ${stato.ruolo}` : ""}` : "Profilo";
    b.setAttribute("aria-label", stato.nome ? `Profilo di ${stato.nome}` : "Profilo");
}

function entraNellApp() {
    document.body.classList.remove("senza-barra");
    document.body.classList.add("senza-schede");   // niente barra in basso: il menu è la prima schermata
    $("#barra").hidden = false;
    $("#schede").hidden = true;
    aggiornaAvatar();
    tornaAlMenu();
    sincronizzaArticoli();
}

function vistaMenu() {
    // "Marco (magazzino)" è il nome breve: nel sottotitolo resta il ruolo, senza ripetere la parentesi.
    const nomeBreve = (stato.nome || "").replace(/\s*\([^)]*\)\s*$/, "").trim();
    titolo("Mondo del Risparmio", [nomeBreve, stato.ruolo].filter(Boolean).join(" · "));
    const radice = vista;
    const oggi = new Date().toLocaleDateString("it-IT", { weekday: "long", day: "numeric", month: "long" });
    const griglia = html(`
        <div class="testata-menu">
            <span class="occhiello">${esc(oggi)}</span>
            <h2>Cosa vuoi fare?</h2>
            <p>Tocca una funzione per iniziare.</p>
        </div>
        <div class="menu">${schedePermesse().map((s) => `
        <button class="tessera" data-tab="${s.id}">
            <span class="bollo-icona">${icona(s.icona)}</span>
            <span class="testo-tessera"><b>${esc(s.nome)}</b><small>${esc(s.descrizione)}</small></span>
            <span class="contatore" hidden></span>
            <span class="apri">${icona("avanti")}</span>
        </button>`).join("")}</div>`);
    griglia.querySelectorAll(".tessera").forEach((b) => b.addEventListener("click", () => mostraScheda(b.dataset.tab)));
    radice.appendChild(griglia);
    // Contatori in parallelo: senza rete restano vuoti, il menu funziona lo stesso
    for (const s of schedePermesse().filter((x) => x.contatore)) {
        s.contatore().then((c) => {
            if (!c || !attiva(radice)) return;
            const t = radice.querySelector(`[data-tab="${s.id}"]`);
            const chip = t.querySelector(".contatore");
            chip.textContent = c.testo;
            chip.hidden = false;
            t.querySelector("small").textContent = c.nota;
        }).catch(() => {});
    }
}

function schermoIntero(fn) {
    document.body.classList.add("senza-barra", "senza-schede");
    $("#barra").hidden = true;
    $("#schede").hidden = true;
    $("#schede").replaceChildren();
    stato.storia = [];
    vistaCorrente = null;
    disegna([fn, []]);
}

// ---------------------------------------------------------------------------------------
// Pannello dal basso
// ---------------------------------------------------------------------------------------
let chiusuraFoglio = null;
function apriFoglio(contenuto, alChiudere = null) {
    const f = $("#foglio");
    f.replaceChildren(typeof contenuto === "string" ? html(contenuto) : contenuto);
    f.hidden = false;
    $("#sfondo-foglio").hidden = false;
    chiusuraFoglio = alChiudere;
    return f;
}
function chiudiFoglio() {
    $("#foglio").hidden = true;
    $("#foglio").replaceChildren();
    $("#sfondo-foglio").hidden = true;
    const fn = chiusuraFoglio;
    chiusuraFoglio = null;
    if (fn) fn();
}
$("#sfondo-foglio").addEventListener("click", chiudiFoglio);

// spunta: frase da spuntare prima di poter confermare (operazioni che non si disfano)
function conferma(testo, dettaglio = "", { tasto = "Conferma", rinuncia = "Annulla", pericolo = false, spunta = "" } = {}) {
    return new Promise((risolvi) => {
        const f = apriFoglio(`
            <h2>${esc(testo)}</h2>
            ${dettaglio ? `<p class="sotto">${dettaglio}</p>` : ""}
            ${spunta ? `<label class="scelta"><input type="checkbox" id="conferma-spunta"><span><b>${esc(spunta)}</b></span></label>` : ""}
            <div class="tasti">
                <button class="tasto contorno" data-r="no">${esc(rinuncia)}</button>
                <button class="tasto ${pericolo ? "pericolo" : "pieno"}" data-r="si" id="conferma-si" ${spunta ? "disabled" : ""}>${esc(tasto)}</button>
            </div>`, () => risolvi(false));
        f.querySelector("#conferma-spunta")?.addEventListener("change", (ev) => { f.querySelector("#conferma-si").disabled = !ev.target.checked; });
        f.querySelector('[data-r="no"]').addEventListener("click", () => chiudiFoglio());
        f.querySelector('[data-r="si"]').addEventListener("click", () => { chiusuraFoglio = null; chiudiFoglio(); risolvi(true); });
    });
}

// Quantità con tastierino grande (si usa anche con i guanti). Restituisce i millesimi o null.
// gia: articolo già contato ("12 pz · Corsia 3"): si sceglie se aggiungere o se il totale è questo;
// allora restituisce { millesimi, inTutto }.
function chiediQuantita(a, { titoloFoglio = a.descrizione, iniziale = "", nota = "", tasto = "Conferma", gia = "" } = {}) {
    return new Promise((risolvi) => {
        const unita = (a.unita || "PZ").toLowerCase();
        const f = apriFoglio(`
            <h2>${esc(titoloFoglio)}</h2>
            <div class="sotto">${esc(a.codice)}${nota ? ` · ${nota}` : ""}</div>
            ${gia ? `<div class="gia-contato">${icona("info")}<span>Già contato: <b>${esc(gia)}</b></span></div>` : ""}
            <div class="display-qta">
                <button class="tasto-icona" data-d="-1" aria-label="Meno uno">${icona("meno")}</button>
                <input id="qta-valore" inputmode="none" virtualkeyboardpolicy="manual" autocomplete="off" value="${esc(iniziale)}" placeholder="0">
                <span class="unita">${esc(unita)}</span>
                <button class="tasto-icona" data-d="1" aria-label="Più uno">${icona("piu")}</button>
            </div>
            <div class="tastierino">
                ${["1", "2", "3", "4", "5", "6", "7", "8", "9", a.unita === "PZ" ? "×" : ",", "0"].map((t) => `<button data-t="${t}">${t}</button>`).join("")}
                <button data-t="del" aria-label="Cancella">${icona("cancella")}</button>
            </div>
            <div class="tasti">${gia ? `<button class="tasto contorno" id="qta-tutto">In tutto sono questi</button>` : ""}
                <button class="tasto pieno largo" id="qta-ok">${icona("ok")}<span>${esc(tasto)}</span></button></div>`,
            () => risolvi(null));
        const campo = f.querySelector("#qta-valore");
        campo.focus();
        let vergine = true;   // il primo tasto sostituisce il valore proposto
        // Sul tasto si legge quanto si sta per registrare: con 3×12 il conto è già fatto
        const scriviTasto = () => {
            const m = quantitaDaTesto(campo.value);
            f.querySelector("#qta-ok span").textContent = m === null ? tasto : `${tasto} ${quantita(m, a.unita)}`;
        };
        // Un codice letto col tastierino aperto finirebbe nella quantità: si riconosce dalla lunghezza e
        // si rimette il numero che c'era prima della lettura (i tasti del lettore arrivano tutti insieme)
        let primaDelLettore = campo.value, ultimoTasto = 0;
        campo.addEventListener("keydown", (ev) => {
            if (ev.key !== "Enter" && ev.timeStamp - ultimoTasto > 150) primaDelLettore = campo.value;
            ultimoTasto = ev.timeStamp;
        });
        f.querySelectorAll("[data-t]").forEach((b) => b.addEventListener("click", () => {
            const t = b.dataset.t;
            if (vergine && t !== "del") campo.value = "";
            vergine = false;
            if (t === "del") campo.value = campo.value.slice(0, -1);
            else if (t === ",") campo.value = (campo.value || "0") + (campo.value.includes(",") ? "" : ",");
            else if (t === "×") campo.value += campo.value && !campo.value.includes("×") ? "×" : "";
            else campo.value = campo.value === "0" ? t : campo.value + t;
            scriviTasto();
        }));
        campo.addEventListener("input", () => { vergine = false; scriviTasto(); });
        f.querySelectorAll("[data-d]").forEach((b) => b.addEventListener("click", () => {
            vergine = false;
            const m = quantitaDaTesto(campo.value || "0") ?? 0;
            campo.value = testoDaMillesimi(Math.max(0, m + Number(b.dataset.d) * 1000));
            scriviTasto();
        }));
        scriviTasto();
        const conferma = (inTutto = false) => {
            if (campo.value.replace(/\D/g, "").length > 6) {
                campo.value = primaDelLettore.replace(/\D/g, "").length > 6 ? "" : primaDelLettore;
                scriviTasto();
                avviso("Prima conferma la quantità, poi leggi il prossimo codice", "errore");
                return;
            }
            const m = quantitaDaTesto(campo.value);
            if (m === null) { avviso("Quantità non valida (es. 12 oppure 1,5)", "errore"); return; }
            if (a.unita === "PZ" && m % 1000 !== 0) { avviso("Per i pezzi serve un numero intero", "errore"); return; }
            chiusuraFoglio = null;
            chiudiFoglio();
            risolvi(gia ? { millesimi: m, inTutto } : m);
        };
        f.querySelector("#qta-ok").addEventListener("click", () => conferma());
        f.querySelector("#qta-tutto")?.addEventListener("click", () => conferma(true));
        campo.addEventListener("keydown", (ev) => { if (ev.key === "Enter") { ev.preventDefault(); conferma(); } });
    });
}

// ---------------------------------------------------------------------------------------
// Lettore di codici: scanner integrato (tastiera + Invio), tastiera o fotocamera
// ---------------------------------------------------------------------------------------
const fotocameraDisponibile = () => "BarcodeDetector" in window && !!navigator.mediaDevices?.getUserMedia && window.isSecureContext;

// Android tira fuori la tastiera anche nei campi che non la vogliono (inputmode="none") quando il lettore
// ci "scrive" il codice: si rimanda giù subito, altrimenti coprirebbe il tasto per confermare
const giuLaTastiera = () => {
    if (document.activeElement?.inputMode === "none") navigator.virtualKeyboard?.hide();
};
let tastieraDopo = 0;
for (const evento of ["keydown", "input", "keyup", "focusin"]) {
    document.addEventListener(evento, () => {
        giuLaTastiera();
        clearTimeout(tastieraDopo);   // Android la mostra anche un attimo dopo l'ultimo tasto
        tastieraDopo = setTimeout(() => { giuLaTastiera(); setTimeout(giuLaTastiera, 250); }, 120);
    }, true);
}

function lettore(contenitore, alCodice, segnaposto = "Leggi o cerca un articolo") {
    const blocco = html(`
        <form class="lettore" autocomplete="off">
            ${icona("barcode")}
            <input class="codice" name="codice" placeholder="${esc(segnaposto)}" inputmode="none" virtualkeyboardpolicy="manual" enterkeyhint="search" autocapitalize="off">
            ${fotocameraDisponibile() ? `<button type="button" class="tasto-icona" data-fotocamera aria-label="Fotocamera">${icona("fotocamera")}</button>` : ""}
            <button type="submit" class="tasto-icona" aria-label="Cerca">${icona("cerca")}</button>
        </form>`);
    const form = blocco.querySelector("form");
    const input = form.querySelector("input");
    // Il campo è sempre pronto per il lettore, ma la tastiera del telefono coprirebbe mezzo schermo a ogni
    // lettura: esce solo toccando il campo per scrivere, e se ne va dopo la ricerca
    const senzaTastiera = () => { input.inputMode = "none"; input.setAttribute("virtualkeyboardpolicy", "manual"); };
    input.addEventListener("pointerdown", () => {
        if (input.inputMode !== "none") return;
        input.inputMode = "search";
        input.removeAttribute("virtualkeyboardpolicy");
        if (document.activeElement === input) { input.blur(); input.focus(); }
    });
    // Una lettura che arriva mentre la precedente si sta ancora salvando non va persa: aspetta
    // il suo turno (il lettore in modalità tastiera non sa che l'app è occupata).
    let occupato = false;
    const inFila = [];
    const invia = async (testo) => {
        if (!testo) return;
        if (occupato) { inFila.push(testo); return; }
        occupato = true;
        try {
            for (let t = testo; t !== undefined && attiva(form); t = inFila.shift()) {
                try { await alCodice(t); } catch (e) { errore(e); }
            }
        } finally {
            occupato = false;
            inFila.length = 0;
            if (attiva(form) && $("#foglio").hidden) input.focus();
        }
    };
    form.addEventListener("submit", (ev) => {
        ev.preventDefault();
        const testo = input.value.trim();
        input.value = "";
        senzaTastiera();
        input.blur();   // chiude la tastiera, se era aperta
        input.focus();
        invia(testo);
    });
    const cam = form.querySelector("[data-fotocamera]");
    if (cam) cam.addEventListener("click", async () => { const c = await leggiConFotocamera(); if (c) invia(c); });
    contenitore.appendChild(blocco);
    input.focus();
    return input;
}

async function leggiConFotocamera() {
    const pannello = $("#fotocamera");
    const video = $("#video");
    let flusso;
    try {
        flusso = await navigator.mediaDevices.getUserMedia({ video: { facingMode: "environment" } });
    } catch (e) {
        avviso(e && e.name === "NotAllowedError"
            ? "Permesso fotocamera negato: attivalo in Impostazioni → App → Palmare MdR → Autorizzazioni"
            : "Fotocamera non disponibile", "errore");
        return null;
    }
    const rilevatore = new BarcodeDetector({ formats: ["ean_13", "ean_8", "upc_a", "upc_e", "code_128", "code_39", "qr_code"] });
    video.srcObject = flusso;
    pannello.hidden = false;
    await video.play();
    return new Promise((risolvi) => {
        let finito = false;
        const fine = (codice) => {
            if (finito) return;
            finito = true;
            flusso.getTracks().forEach((t) => t.stop());
            pannello.hidden = true;
            risolvi(codice);
        };
        $("#chiudi-fotocamera").onclick = () => fine(null);
        const giro = async () => {
            if (finito) return;
            try {
                const trovati = await rilevatore.detect(video);
                if (trovati.length) { if (navigator.vibrate) navigator.vibrate(40); return fine(trovati[0].rawValue); }
            } catch { /* fotogramma non pronto */ }
            requestAnimationFrame(giro);
        };
        giro();
    });
}
$("#chiudi-fotocamera").innerHTML = icona("chiudi");

// Cerca un articolo (server, oppure copia locale se il server non risponde). Con più
// risultati fa scegliere in un pannello.
// sconosciuto: se il server risponde che non c'è, restituisce SCONOSCIUTO invece dell'avviso
// (la scheda Carico propone di creare l'articolo).
const SCONOSCIUTO = Symbol("sconosciuto");
// senza rete e senza trovarlo nel palmare: non si sa se esiste
const NON_SI_SA = Symbol("non si sa");
async function trovaArticolo(testo, { sconosciuto = false } = {}) {
    let lista;
    try {
        lista = await server.rpc("cerca_articolo", { p_testo: testo, p_limite: 30 });
    } catch (e) {
        if (!e.temporaneo || e.stato === 401) { errore(e); return null; }
        lista = await archivio.cerca(testo).catch(() => []);
        if (!lista.length) {
            if (sconosciuto) return NON_SI_SA;
            const { articoli } = await archivio.stato().catch(() => ({ articoli: 0 }));
            avviso(articoli ? `Senza rete: "${testo}" non è nell'archivio del palmare` : "Server non raggiungibile", "errore");
            return null;
        }
    }
    if (!lista.length) {
        if (sconosciuto) return SCONOSCIUTO;
        avviso(`Nessun articolo per "${testo}"`, "errore");
        return null;
    }
    if (lista.length === 1 || lista[0].trovato_per !== "descrizione") return lista[0];
    return new Promise((risolvi) => {
        const f = apriFoglio(`<h2>Scegli l'articolo</h2><div class="sotto">${lista.length} risultati per "${esc(testo)}"</div>
            <ul class="elenco" style="margin-top:12px"></ul>`, () => risolvi(null));
        const ul = f.querySelector("ul");
        for (const a of lista) {
            const li = html(`<li class="riga-elenco toccabile"><div class="testo"><b>${esc(a.descrizione)}</b>
                <small>${esc(a.codice)}${a.attivo ? "" : " · non attivo"}</small></div>
                <div class="num">${euro(a.prezzo_vendita)}</div></li>`).firstElementChild;
            li.addEventListener("click", () => { chiusuraFoglio = null; chiudiFoglio(); risolvi(a); });
            ul.appendChild(li);
        }
    });
}

// ---------------------------------------------------------------------------------------
// Accesso e configurazione
// ---------------------------------------------------------------------------------------
function intestazioneAccesso(sotto) {
    return `<img class="logo" src="icona.svg" alt=""><h1>Mondo del Risparmio</h1><p class="sotto">${sotto}</p>`;
}

function vistaConfigurazione() {
    vista.appendChild(html(`
        <div class="accesso">
            ${intestazioneAccesso("Collega il palmare al server del negozio")}
            <p class="sotto">Leggi il <b>QR</b> della gestione (scheda Palmare) con il lettore${fotocameraDisponibile() ? " o la fotocamera" : ""}, oppure fallo cercare.</p>
            <button class="tasto cerca-server largo" id="cerca-server" type="button">${icona("cerca")}<span>Cerca il server</span></button>
            ${fotocameraDisponibile() ? `<button class="tasto contorno largo" id="qr-fotocamera" type="button">${icona("fotocamera")}Leggi il QR con la fotocamera</button>` : ""}
            <form id="imp">
                <label class="etichetta">Indirizzo del server</label>
                <input class="campo" name="url" placeholder="es. 192.168.1.10" value="${esc(server.url)}" inputmode="url" autocapitalize="off" spellcheck="false">
                <details class="avanzate" ${server.apikey && !server.url ? "open" : ""}>
                    <summary>Chiave a mano (solo se il server non la dà)</summary>
                    <textarea class="campo" name="chiave" rows="3" autocapitalize="off" spellcheck="false" placeholder="anon_key di config\\chiavi.txt">${esc(server.apikey)}</textarea>
                </details>
                <button class="tasto pieno largo" type="submit" style="margin-top:20px">Collega</button>
            </form>
            ${server.configurato ? `<button class="tasto contorno largo" id="annulla-imp" style="margin-top:10px">Annulla</button>` : ""}
        </div>`));
    const form = $("#imp", vista);
    // Il QR letto (lettore in modalità tastiera nel campo indirizzo, o fotocamera) compila e salva tutto
    const daQr = (testo) => {
        const c = leggiConfigurazione(testo);
        if (!c) return false;
        form.url.value = c.server || "";
        form.chiave.value = c.apikey || "";
        // Il token nel QR serve solo con un repository privato: si prende senza mostrarlo
        if (c.token !== undefined) aggiornamenti.token = c.token;
        form.requestSubmit();
        return true;
    };
    form.url.focus();
    const radice = vista;
    const collegato = (url, chiave) => {
        server.configura(url, chiave);
        avviso("Server collegato");
        // Chi era già entrato (il server ha solo cambiato indirizzo) non deve rifare niente
        if (server.collegato) avvioApp(); else mostraAccesso();
    };
    const tastoCerca = $("#cerca-server", vista);
    const cerca = async (daSolo = false) => {
        const scritta = tastoCerca.querySelector("span");
        tastoCerca.disabled = true;
        const trovato = await cercaServer(retiDaProvare(server.url), (url) => attiva(radice) ? chiaveVeloce(url) : null,
                                          { avanzamento: () => { scritta.textContent = "Cerco nella rete…"; } });
        if (!attiva(radice)) return;
        if (trovato) return collegato(trovato.url, trovato.chiave);
        scritta.textContent = "Cerca il server";
        tastoCerca.disabled = false;
        if (!daSolo) avviso("Server non trovato: controlla che il palmare sia sul Wi-Fi del negozio e che il PC server sia acceso", "errore");
    };
    tastoCerca.addEventListener("click", () => cerca());
    if (!server.configurato) cerca(true);
    form.addEventListener("submit", async (ev) => {
        ev.preventDefault();
        if (daQr(form.url.value)) return;
        const url = indirizzoServer(form.url.value);
        if (!url) { avviso("Indirizzo non valido (es. 192.168.1.10)", "errore"); return; }
        let chiave = form.chiave.value.trim();
        const tasto = form.querySelector('button[type="submit"]');
        if (!chiave || url !== server.url) {
            // La chiave la dà il server: chi configura scrive solo l'indirizzo
            tasto.disabled = true;
            try {
                chiave = await chiaveDalServer(url);
            } catch (e) {
                if (!chiave) {
                    form.querySelector("details").open = true;
                    avviso(`Chiave non ricevuta: ${e.message}. Controlla l'indirizzo, o scrivi la chiave a mano`, "errore");
                    return;
                }
            } finally {
                tasto.disabled = false;
            }
        }
        collegato(url, chiave);
    });
    const cam = $("#qr-fotocamera", vista);
    if (cam) cam.addEventListener("click", async () => {
        const c = await leggiConFotocamera();
        if (c && !daQr(c)) avviso("Non è un QR di configurazione del palmare", "errore");
    });
    const ann = $("#annulla-imp", vista);
    if (ann) ann.addEventListener("click", () => { if (server.collegato) avvioApp(); else mostraAccesso(); });
}

// Per cercare il server si provano centinaia di indirizzi: nell'APK con i tempi corti della rete di
// Android (la fetch di Capacitor non si ferma da sola), nel browser con la fetch normale
async function chiaveVeloce(url) {
    const http = window.Capacitor?.isNativePlatform?.() && window.Capacitor.Plugins?.CapacitorHttp;
    if (!http) return chiaveDalServer(url, fetch, 1500);
    const r = await http.request({ url: `${url}/mdr/presentazione`, method: "GET", connectTimeout: 1500, readTimeout: 1500 });
    const o = typeof r.data === "string" ? JSON.parse(r.data) : r.data;
    return r.status === 200 && o?.servizio === "mondo-del-risparmio" ? o.anon_key : null;
}

function mostraAccesso() { schermoIntero(vistaAccesso); }

// Chi lavora col palmare: li dice il server appena entra qualcuno, poi basta toccare il proprio nome
const leggiNomi = () => { try { return JSON.parse(localStorage.getItem("mdr.nomi")) || []; } catch { return []; } };
async function ricordaNomi() {
    try {
        const righe = await server.leggi("operatori?select=nome&attivo=is.true&eliminato=is.false&ruolo=in.(amministratore,responsabile,magazziniere)&order=nome");
        const nomi = [...new Set([...righe.map((r) => r.nome.trim()), stato.nome.trim()])].filter(Boolean);
        localStorage.setItem("mdr.nomi", JSON.stringify(nomi.sort((a, b) => a.localeCompare(b, "it"))));
    } catch { /* restano quelli di prima */ }
}
const iniziali = (nome) => (String(nome || "").match(/[\p{L}\p{N}]+/gu) || []).slice(0, 2).map((p) => p[0]).join("").toUpperCase();

function vistaAccesso() {
    // "mdr.nome", "mdr.email": salvati dalle versioni col PIN e con la password
    const ultimo = localStorage.getItem("mdr.nome") || (localStorage.getItem("mdr.email") || "").replace(/@negozio\.lan$/i, "");
    const nomi = leggiNomi().length ? leggiNomi() : [ultimo].filter(Boolean);
    vista.appendChild(html(`
        <div class="accesso">
            ${intestazioneAccesso(nomi.length ? "Tocca il tuo nome" : "Scrivi il tuo nome")}
            ${nomi.length ? `<div class="nomi">${nomi.map((n) => `
                <button class="nome" type="button"><span class="iniziali">${esc(iniziali(n))}</span><span>${esc(n)}</span></button>`).join("")}</div>
                <button class="tasto contorno largo" id="altro-nome" type="button">${icona("utente")}Altro nome</button>` : ""}
            <form id="login" autocomplete="off" ${nomi.length ? "hidden" : ""}>
                <label class="etichetta">Nome</label>
                <input class="campo" name="nome" type="text" autocomplete="off" spellcheck="false" required>
                <button class="tasto pieno largo" type="submit" style="margin-top:22px">Entra</button>
            </form>
            <button class="tasto contorno largo" id="vai-imp" style="margin-top:10px">${icona("server")}Server</button>
        </div>`));
    const radice = vista;
    const login = $("#login", vista);
    $("#vai-imp", vista).addEventListener("click", () => schermoIntero(vistaConfigurazione));
    $("#altro-nome", vista)?.addEventListener("click", (ev) => { login.hidden = false; ev.currentTarget.hidden = true; login.elements.nome.focus(); });
    const entra = async (nome) => {
        const tasti = radice.querySelectorAll("button");
        tasti.forEach((b) => { b.disabled = true; });
        try {
            await server.accedi(nome);
            await caricaOperatore();
            if (!stato.ruolo) {
                server.esci();
                avviso("Utente non abilitato: chiedi all'amministratore", "errore");
                return;
            }
            localStorage.setItem("mdr.nome", stato.nome || nome.trim());
            localStorage.removeItem("mdr.email");
            entraNellApp();
        } catch (e) {
            avviso(e.stato === 400 && /pin/i.test(e.message)
                ? "Il server è di una versione che chiede ancora il PIN: in gestione fai «Aggiorna tutto»" : e.message, "errore");
        } finally {
            tasti.forEach((b) => { b.disabled = false; });
        }
    };
    vista.querySelectorAll(".nome").forEach((b, i) => b.addEventListener("click", () => entra(nomi[i])));
    login.addEventListener("submit", (ev) => { ev.preventDefault(); entra(login.elements.nome.value); });
    if (!nomi.length) login.elements.nome.focus();
}

async function caricaOperatore() {
    stato.ruolo = await server.rpc("ruolo_corrente");
    try {
        const [o] = await server.leggi(`operatori?select=nome&id=eq.${server.utente}`);
        stato.nome = o?.nome || "";
    } catch { stato.nome = server.nome; }
    localStorage.setItem("mdr.operatore", JSON.stringify({ ruolo: stato.ruolo, nome: stato.nome }));
    aggiornaAvatar();
    if (stato.ruolo) ricordaNomi();
}

// ---------------------------------------------------------------------------------------
// Profilo: operatore, archivio offline, coda, server, uscita
// ---------------------------------------------------------------------------------------
async function apriProfilo() {
    const s = await archivio.stato().catch(() => ({ articoli: 0, aggiornato: null }));
    // [elemento, posizione nella coda] delle registrazioni rifiutate dal server
    const rifiutate = coda.elementi().map((e, i) => [e, i]).filter(([e]) => e.rifiutata);
    const pronta = aggiornamenti.pronta;
    const apk = await aggiornamenti.apkDaInstallare().catch(() => null);
    const f = apriFoglio(`
        <div class="intestazione">
            <div class="bollo-icona avatar-grande">${inizialiOperatore() || icona("utente")}</div>
            <div><h2>${esc(stato.nome || "Operatore")}</h2><div class="sotto">${esc(stato.ruolo || "")}</div></div>
        </div>
        <div class="sezione">Sincronizzazione</div>
        <ul class="elenco">
            <li class="riga-elenco"><div class="testo"><b>Articoli nel palmare</b>
                <small>${s.articoli} articoli${s.aggiornato ? ` · aggiornati alle ${new Date(s.aggiornato).toLocaleTimeString("it-IT", { hour: "2-digit", minute: "2-digit" })}` : ""}</small></div>
                <button class="tasto-icona" id="sincronizza" aria-label="Aggiorna">${icona("aggiorna")}</button></li>
            <li class="riga-elenco"><div class="testo"><b>Registrazioni da inviare</b>
                <small>${coda.inAttesa} in coda${rifiutate.length ? ` · ${rifiutate.length} rifiutate dal server` : ""}</small></div>
                <button class="tasto-icona" id="invia-coda" aria-label="Invia ora">${icona("aggiorna")}</button></li>
            ${rifiutate.map(([e, i]) => `<li class="riga-elenco"><div class="testo"><b>${esc(e.descrizione)}</b>
                <small style="color:var(--rosso)">${esc(e.errore)}</small></div>
                <button class="tasto-icona" data-togli="${i}" aria-label="Togli">${icona("chiudi")}</button></li>`).join("")}
            <li class="riga-elenco"><div class="testo"><b>Server</b><small>${esc(server.url)}</small></div></li>
        </ul>
        <div class="sezione">App</div>
        <ul class="elenco">
            <li class="riga-elenco"><div class="testo"><b>Versione ${esc(VERSIONE)}</b>
                <small>${esc(statoAggiornamenti(pronta, apk))}</small></div>
                ${aggiornamenti.attivo ? `<button class="tasto-icona" id="controlla-agg" aria-label="Controlla aggiornamenti">${icona("aggiorna")}</button>` : ""}</li>
            ${pronta ? `<li class="riga-elenco"><div class="testo"><b>Versione ${esc(pronta.versione)} pronta</b>
                <small>Si applica alla prossima apertura, o subito</small></div>
                <button class="tasto pieno" id="riavvia-agg">Riavvia</button></li>` : ""}
            ${apk ? `<li class="riga-elenco"><div class="testo"><b>Nuova app ${esc(apk.versione)}</b>
                <small>Android chiede di confermare l'installazione</small></div>
                <button class="tasto pieno" id="installa-apk">Installa</button></li>` : ""}
        </ul>
        <div class="tasti">
            <button class="tasto contorno" id="imp-server">${icona("server")}Server</button>
            <button class="tasto pericolo" id="esci">${icona("esci")}Cambia persona</button>
        </div>`);
    f.querySelector("#sincronizza").addEventListener("click", async () => {
        chiudiFoglio();
        const n = await sincronizzaArticoli(true);
        if (n !== null) avviso(`Archivio aggiornato (${n} articoli cambiati)`);
    });
    f.querySelector("#invia-coda").addEventListener("click", async () => { await coda.invia(); aggiornaBarra(); chiudiFoglio(); apriProfilo(); });
    f.querySelectorAll("[data-togli]").forEach((b) => b.addEventListener("click", () => {
        coda.togli(Number(b.dataset.togli));
        aggiornaBarra(); chiudiFoglio(); apriProfilo();
    }));
    f.querySelector("#imp-server").addEventListener("click", () => { chiudiFoglio(); schermoIntero(vistaConfigurazione); });
    f.querySelector("#controlla-agg")?.addEventListener("click", async () => {
        chiudiFoglio();
        await controllaAggiornamenti(true);
        apriProfilo();
    });
    f.querySelector("#riavvia-agg")?.addEventListener("click", async () => {
        if (coda.inAttesa && !await conferma("Riavviare comunque?", "Ci sono registrazioni non ancora inviate: restano nel palmare.", { tasto: "Riavvia" })) return;
        aggiornamenti.applicaPronta();
    });
    f.querySelector("#installa-apk")?.addEventListener("click", async () => {
        try { await aggiornamenti.installaApk(); } catch (e) { avviso(e.message, "errore"); }
    });
    f.querySelector("#esci").addEventListener("click", async () => {
        chiudiFoglio();
        if (coda.inAttesa && !await conferma("Cambiare persona adesso?", "Ci sono conte non ancora inviate: partiranno col nome di chi entra.", { tasto: "Cambia", pericolo: true })) return;
        server.esci();
        stato.ruolo = null;
        localStorage.removeItem("mdr.operatore");
        mostraAccesso();
    });
}

let sincronizzazioneInCorso = false;
async function sincronizzaArticoli(manuale = false) {
    if (sincronizzazioneInCorso || !server.collegato) return null;
    sincronizzazioneInCorso = true;
    try {
        return await archivio.sincronizza(server);
    } catch (e) {
        if (manuale) errore(e);
        return null;
    } finally {
        sincronizzazioneInCorso = false;
    }
}

// ---------------------------------------------------------------------------------------
// Prezzi
// ---------------------------------------------------------------------------------------
function vistaPrezzi() {
    titolo("Cerca articolo", "Prezzo, giacenza ed etichette");
    const risultato = document.createElement("div");
    lettore(vista, async (testo) => {
        const a = await trovaArticolo(testo);
        if (!a) return;
        const unita = a.unita.toLowerCase();
        const sottoScorta = a.giacenza !== null && a.giacenza < a.scorta_minima;
        risultato.replaceChildren(html(`
            <div class="scheda articolo">
                <div class="intestazione">
                    <div class="bollo-icona">${icona("scatola")}</div>
                    <div style="min-width:0"><h2>${esc(a.descrizione)}</h2>
                        <div class="sotto">${esc(a.codice)} · reparto ${esc(a.numero_reparto)}
                        ${a.attivo ? "" : ' · <span class="pastiglia meno">non attivo</span>'}
                        ${a.offline ? ' · <span class="pastiglia piu">dati del palmare</span>' : ""}</div></div>
                </div>
                <div class="sopra-prezzo">Prezzo di vendita</div>
                <div class="prezzo">${euro(a.prezzo_vendita)}${a.unita === "PZ" ? "" : ` <small>/ ${esc(unita)}</small>`}</div>
                <div class="griglia-dati">
                    <div class="dato ${sottoScorta ? "allarme" : ""}"><span>Giacenza</span><b>${a.giacenza === null ? "—" : quantita(a.giacenza, a.unita)}</b></div>
                    <div class="dato"><span>Scorta minima</span><b>${a.scorta_minima === null ? "—" : quantita(a.scorta_minima, a.unita)}</b></div>
                    ${a.costo_ultimo === null ? "" : `<div class="dato"><span>Costo ultimo</span><b>${euro(a.costo_ultimo)}</b></div>`}
                    <div class="dato"><span>Barcode</span><b style="font-size:15px">${a.barcode.map(esc).join("<br>") || "—"}</b></div>
                </div>
                <div class="tasti"><button class="tasto largo" id="etichetta">${icona("etichetta")}Richiedi etichetta</button></div>
            </div>`));
        $("#etichetta", risultato).addEventListener("click", async () => {
            try {
                await server.rpc("richiedi_etichetta", { p_articolo_id: a.id });
                avviso("Etichetta richiesta");
            } catch (e) { errore(e); }
        });
    });
    vista.appendChild(risultato);
    risultato.appendChild(vuoto("barcode", "Leggi un codice a barre", "oppure scrivi codice o descrizione"));
}

// ---------------------------------------------------------------------------------------
// Inventario
// ---------------------------------------------------------------------------------------
// Codici letti che il gestionale non conosce e che non si sono creati subito (di fretta, o senza rete):
// restano qui finché non si sistemano, così a fine conta non manca niente
const leggiDaSistemare = () => { try { return JSON.parse(localStorage.getItem("mdr.daSistemare")) || []; } catch { return []; } };
const salvaDaSistemare = (l) => localStorage.setItem("mdr.daSistemare", JSON.stringify(l));
const numero = (n) => Number(n).toLocaleString("it-IT", { useGrouping: "always" });

// Le conte aperte: una sola per tutti, si entra e si conta insieme. Il server ne tiene aperta una alla
// volta; se un giorno saranno di più, qui si scelgono.
async function vistaInventario() {
    titolo("Inventario", "Conte aperte");
    const radice = vista;
    vista.appendChild(caricamento());
    let aperte;
    try {
        aperte = await server.leggi("v_inventari?stato=eq.aperto&order=aperto_at.desc");
        localStorage.setItem("mdr.inventari", JSON.stringify(aperte));
        localStorage.removeItem("mdr.inventario");   // fino alla 1.4.0
    } catch (e) {
        if (!e.temporaneo || e.stato === 401) { errore(e); return; }
        try { aperte = JSON.parse(localStorage.getItem("mdr.inventari")) || []; } catch { aperte = []; }
    }
    if (!attiva(radice)) return;
    vista.replaceChildren();

    const capo = puo("amministratore", "responsabile");
    if (!aperte.length) {
        vista.appendChild(vuoto("inventario", "Nessuna conta aperta",
            capo ? "Aprine una: gli altri palmari la vedono qui e contano insieme a te. Alla fine le giacenze diventano quelle contate."
                 : "La apre il responsabile: poi compare qui e puoi partecipare."));
        if (capo) {
            const b = html(`<button class="tasto pieno largo" id="apri-inventario">${icona("piu")}Inizia una conta</button>`).firstElementChild;
            b.addEventListener("click", apriNuovoInventario);
            vista.appendChild(b);
        }
        return;
    }
    for (const inv of aperte) {
        const quando = new Date(inv.aperto_at).toLocaleString("it-IT", { day: "numeric", month: "long", hour: "2-digit", minute: "2-digit" });
        const scheda = html(`
            <div class="scheda conta-aperta">
                <h2>${esc(inv.descrizione)}</h2>
                <div class="sotto">${inv.reparti ? `Reparti ${esc(inv.reparti.join(", "))}` : "Tutto il negozio"}<br>
                    Aperta${inv.aperto_da ? ` da ${esc(inv.aperto_da)}` : ""} il ${esc(quando)}</div>
                <div class="conta-numeri"><b>${numero(inv.articoli_contati)}</b><span>articoli già contati</span></div>
                <button class="tasto pieno largo" data-partecipa>${icona("inventario")}Partecipa</button>
            </div>`).firstElementChild;
        scheda.querySelector("[data-partecipa]").addEventListener("click", () => mostra(vistaConta, inv));
        vista.appendChild(scheda);
    }
    if (capo) vista.appendChild(html(`<p class="nota">Per iniziare una conta diversa, prima si chiude questa.</p>`));
}

async function vistaConta(inv) {
    const radice = vista;
    titolo("Conta", inv.descrizione || "In corso");
    const unoPerLettura = localStorage.getItem("mdr.unoPerLettura") === "1";
    vista.appendChild(html(`
        <div class="scheda conta-testata">
            <div class="conta-numeri"><b id="conteggio">${numero(inv.articoli_contati)}</b>
                <span>articoli contati${inv.reparti ? ` · reparti ${esc(inv.reparti.join(", "))}` : " in tutto il negozio"}</span></div>
            <label class="interruttore" style="margin-top:6px"><span>Ogni lettura conta 1 pezzo</span>
                <input type="checkbox" id="uno" ${unoPerLettura ? "checked" : ""}></label>
        </div>`));
    $("#uno", vista).addEventListener("change", (ev) => {
        localStorage.setItem("mdr.unoPerLettura", ev.target.checked ? "1" : "0");
        input.focus();
    });

    const input = lettore(vista, leggiCodice);

    const sistemare = document.createElement("div");
    vista.appendChild(sistemare);
    vista.appendChild(html(`<div class="sezione">Le tue ultime conte</div>`));
    const ultime = document.createElement("div");
    vista.appendChild(ultime);
    vista.appendChild(html(`<div class="tasti"><button class="tasto contorno largo" id="riepilogo">Controlla e chiudi ${icona("avanti")}</button></div>`));
    $("#riepilogo", vista).addEventListener("click", () => mostra(vistaRiepilogoInventario, inv));

    // Le conte di chi usa il palmare: quelle sul server (anche di prima di chiudere l'app) e quelle in coda
    let conte = coda.elementi().filter((e) => e.rpc === "registra_conta" && e.parametri.p.inventario_id === inv.id)
        .map((e) => ({ ...e.parametri.p, descrizione: e.nomeArticolo || e.descrizione.replace(/^Conta /, "").replace(/: [^:]*$/, ""), unita: e.unita })).reverse();
    disegnaUltime();
    disegnaDaSistemare();
    const allaCoda = () => { if (attiva(radice)) disegnaUltime(); else document.removeEventListener("coda", allaCoda); };
    document.addEventListener("coda", allaCoda);
    server.leggi(`inventari_conte?inventario_id=eq.${inv.id}&operatore_id=eq.${server.utente}&annullata=is.false`
                 + "&order=contata_at.desc&limit=30&select=id,articolo_id,quantita,contata_at,articoli(descrizione,unita)").then((righe) => {
        const gia = new Set(conte.map((c) => c.id));
        conte = [...conte, ...righe.filter((r) => !gia.has(r.id)).map((r) => ({ ...r, descrizione: r.articoli?.descrizione, unita: r.articoli?.unita }))];
        if (attiva(radice)) disegnaUltime();
    }).catch(() => {});

    function disegnaUltime() {
        if (!conte.length) {
            ultime.replaceChildren(vuoto("barcode", "Inizia a leggere", "Leggi un codice, scrivi quanti sono, avanti col prossimo."));
            return;
        }
        const inCoda = new Map(coda.elementi().filter((e) => e.rpc === "registra_conta").map((e) => [e.parametri.p.id, e]));
        ultime.replaceChildren(html(`<ul class="elenco">${conte.slice(0, 30).map((c, i) => {
            const e = inCoda.get(c.id);
            return `<li class="riga-elenco conta"><div class="testo"><b>${esc(c.descrizione)}</b>
                <small>${e?.rifiutata ? `<span style="color:var(--rosso)">${esc(e.errore)}</span>` : e ? "aspetta la rete"
                    : `ore ${new Date(c.contata_at || Date.now()).toLocaleTimeString("it-IT", { hour: "2-digit", minute: "2-digit" })}`}</small></div>
                <span class="pastiglia ${e?.rifiutata ? "meno" : e ? "piu" : "ok"}">${quantita(c.quantita, c.unita)}</span>
                <button class="tasto-icona" data-annulla="${i}" aria-label="Togli questa conta">${icona("chiudi")}</button></li>`;
        }).join("")}</ul>`));
        ultime.querySelectorAll("[data-annulla]").forEach((b) => b.addEventListener("click", () => togli(conte[Number(b.dataset.annulla)])));
    }

    async function togli(c) {
        if (!await conferma("Togliere questa conta?", `${esc(c.descrizione)}: ${quantita(c.quantita, c.unita)}`, { tasto: "Togli", pericolo: true })) return;
        try {
            // Rifiutata dal server: è rimasta solo qui
            const posto = coda.elementi().findIndex((e) => e.rifiutata && e.parametri.p?.id === c.id);
            if (posto >= 0) coda.togli(posto);
            else await coda.esegui("annulla_conta", { p_conta_id: c.id }, `Togli la conta di ${c.descrizione}`);
            conte = conte.filter((x) => x.id !== c.id);
            disegnaUltime();
            avviso("Conta tolta");
            aggiornaConteggio();
        } catch (e) { errore(e); }
        input.focus();
    }

    function disegnaDaSistemare() {
        const lista = leggiDaSistemare();
        sistemare.replaceChildren(...(lista.length ? [html(`
            <div class="sezione">Codici da sistemare · ${lista.length}</div>
            <ul class="elenco">${lista.map((c, i) => `
                <li class="riga-elenco"><div class="testo"><b>${esc(c.codice)}</b><small>da creare o ricontrollare</small></div>
                    <button class="tasto contorno" data-riprova="${i}">Sistema</button>
                    <button class="tasto-icona" data-via="${i}" aria-label="Togli">${icona("chiudi")}</button></li>`).join("")}</ul>`)] : []));
        sistemare.querySelectorAll("[data-riprova]").forEach((b) => b.addEventListener("click", () => leggiCodice(lista[Number(b.dataset.riprova)].codice).catch(errore)));
        sistemare.querySelectorAll("[data-via]").forEach((b) => b.addEventListener("click", async () => {
            const c = lista[Number(b.dataset.via)];
            if (!await conferma("Togliere questo codice dall'elenco?", `${esc(c.codice)}: la merce con questo codice non risulterà contata.`, { tasto: "Togli", pericolo: true })) return;
            sistemato(c.codice);
        }));
    }
    function sistemato(codice) {
        const lista = leggiDaSistemare();
        if (!lista.some((c) => c.codice === codice)) return;
        salvaDaSistemare(lista.filter((c) => c.codice !== codice));
        disegnaDaSistemare();
    }
    function daSistemare(codice) {
        const lista = leggiDaSistemare();
        if (!lista.some((c) => c.codice === codice)) salvaDaSistemare([...lista, { codice }]);
        disegnaDaSistemare();
    }

    async function leggiCodice(testo) {
        let a = await trovaArticolo(testo, { sconosciuto: true });
        if (a === SCONOSCIUTO || a === NON_SI_SA) {
            if (!/^[0-9]{6,14}$/.test(testo)) { avviso(`Nessun articolo per "${testo}"`, "errore"); return; }
            if (a === NON_SI_SA) {
                daSistemare(testo);
                avviso(`Senza rete non trovo ${testo}: è fra i codici da sistemare`, "attenzione");
                return;
            }
            suono("errore");
            let reparti;
            if (await conferma("Codice nuovo", `${esc(testo)} non è nel gestionale. Lo crei adesso con nome e prezzo, o lo sistemi dopo?`,
                               { tasto: "Crea adesso", rinuncia: "Dopo" })) {
                try { reparti = await server.leggi("reparti?select=numero_rt,descrizione&order=numero_rt"); } catch (e) { errore(e); }
            }
            a = reparti ? await nuovoArticolo(testo, reparti, null) : null;
            if (!a) { daSistemare(testo); return; }
        }
        if (!a) return;
        // Subito, prima del tastierino (il server lo ricontrolla comunque)
        if (inv.reparti && a.numero_reparto != null && !inv.reparti.includes(a.numero_reparto)) {
            avviso(`${a.descrizione}: reparto ${a.numero_reparto}, fuori dai reparti di questo inventario`, "errore");
            return;
        }
        if ($("#uno", radice).checked) { if (await registraConta(a, 1000)) sistemato(testo); return; }
        const gia = await giaContato(a);
        const r = await chiediQuantita(a, { gia: gia ? gia.testo : "", tasto: gia ? "Aggiungi" : "Conta",
                                            nota: a.prezzo_vendita == null ? "" : euro(a.prezzo_vendita) });
        if (r === null) return;
        const fatto = gia ? (r.inTutto ? await correggi(a, r.millesimi) : await registraConta(a, r.millesimi)) : await registraConta(a, r);
        if (fatto) sistemato(testo);
    }

    // Da chiunque e con qualunque palmare: chi trova un articolo già contato lo sa prima di contarlo due volte
    async function giaContato(a) {
        const mie = coda.elementi().filter((e) => e.rpc === "registra_conta" && !e.rifiutata && e.parametri.p.articolo_id === a.id && e.parametri.p.inventario_id === inv.id);
        let totale = mie.reduce((s, e) => s + e.parametri.p.quantita, 0);
        const chi = mie.length ? [stato.nome] : [];
        try {
            const righe = await server.leggi(`inventari_conte?inventario_id=eq.${inv.id}&articolo_id=eq.${a.id}&annullata=is.false&select=quantita,operatori(nome)`);
            for (const r of righe) { totale += r.quantita; chi.push(r.operatori?.nome); }
        } catch { /* senza rete si sa solo delle conte di questo palmare */ }
        if (!chi.length) return null;
        return { testo: [quantita(totale, a.unita), [...new Set(chi.filter(Boolean))].join(", ")].filter(Boolean).join(" · ") };
    }

    // "In tutto sono questi": la conta nuova prende il posto di tutte le altre dell'articolo. Prima si
    // registra la nuova e poi si tolgono le vecchie: se cade la rete non resta mai senza conta.
    async function correggi(a, millesimi) {
        let vecchie;
        try {
            await coda.invia();
            if (coda.inAttesa) throw new ErroreServer(0, null, "Per correggere serve la rete: riprova fra poco");
            vecchie = await server.leggi(`inventari_conte?inventario_id=eq.${inv.id}&articolo_id=eq.${a.id}&annullata=is.false&select=id,operatore_id`);
        } catch (e) { errore(e); return false; }
        if (!puo("amministratore", "responsabile") && vecchie.some((c) => c.operatore_id !== server.utente)) {
            avviso("L'ha contato un'altra persona: la corregge lei, o il responsabile", "errore");
            return false;
        }
        if (!await registraConta(a, millesimi, true)) return false;
        const via = new Set(vecchie.map((c) => c.id));
        try {
            for (const id of via) await coda.esegui("annulla_conta", { p_conta_id: id }, `Togli la conta vecchia di ${a.descrizione}`);
        } catch (e) { errore(e); return false; }
        conte = conte.filter((c) => !via.has(c.id));
        disegnaUltime();
        avviso(`${a.descrizione}: corretto, in tutto ${quantita(millesimi, a.unita)}`);
        return true;
    }

    async function aggiornaConteggio() {
        try {
            const [r] = await server.leggi(`v_inventari?id=eq.${inv.id}&select=articoli_contati`);
            const el = $("#conteggio", radice);
            if (r && el) el.textContent = numero(r.articoli_contati);
        } catch { /* solo informativo */ }
    }

    async function registraConta(a, millesimi, zitto = false) {
        const id = nuovoId();
        const p = { id, inventario_id: inv.id, articolo_id: a.id, quantita: millesimi };
        try {
            const totale = await coda.esegui("registra_conta", { p }, `Conta ${a.descrizione}: ${quantita(millesimi, a.unita)}`,
                                             { nomeArticolo: a.descrizione, unita: a.unita });
            conte.unshift({ ...p, contata_at: Date.now(), descrizione: a.descrizione, unita: a.unita });
            disegnaUltime();
            if (totale === null) avviso("Senza rete: conta in coda", "attenzione");
            else { if (!zitto) avviso(`${a.descrizione}: totale ${quantita(totale, a.unita)}`); aggiornaConteggio(); }
            return true;
        } catch (e) { errore(e); return false; }
    }
}

async function apriNuovoInventario() {
    let reparti = [];
    try { reparti = await server.leggi("reparti?select=numero_rt,descrizione&order=numero_rt"); } catch (e) { errore(e); return; }
    const oggi = new Date().toLocaleDateString("it-IT", { day: "2-digit", month: "2-digit", year: "numeric" });
    const f = apriFoglio(`
        <h2>Inizia la conta</h2>
        <form id="apri">
            <label class="etichetta">Nome</label>
            <input class="campo" name="descrizione" required value="Conta del ${oggi}">
            <label class="etichetta">Cosa si conta</label>
            <label class="scelta"><input type="radio" name="cosa" value="tutto" checked><span><b>Tutto il negozio</b><small>Per ripartire da zero con le giacenze</small></span></label>
            <label class="scelta"><input type="radio" name="cosa" value="reparti"><span><b>Solo alcuni reparti</b><small>Gli altri non si toccano</small></span></label>
            <div class="scelte-reparti" hidden>${reparti.map((r) => `
                <label class="scelta"><input type="checkbox" name="reparto" value="${r.numero_rt}"><span><b>${esc(r.numero_rt)} · ${esc(r.descrizione)}</b></span></label>`).join("")}</div>
            <div class="tasti"><button class="tasto pieno largo" type="submit">Inizia</button></div>
        </form>`);
    const form = f.querySelector("#apri");
    form.querySelectorAll('[name="cosa"]').forEach((r) => r.addEventListener("change", () => {
        form.querySelector(".scelte-reparti").hidden = new FormData(form).get("cosa") !== "reparti";
    }));
    form.addEventListener("submit", async (ev) => {
        ev.preventDefault();
        const d = new FormData(form);
        const scelti = d.get("cosa") === "reparti" ? d.getAll("reparto").map(Number) : null;
        if (scelti && !scelti.length) { avviso("Scegli almeno un reparto", "errore"); return; }
        try {
            await server.rpc("apri_inventario", { p: { id: nuovoId(), descrizione: d.get("descrizione"), reparti: scelti } });
            chiudiFoglio();
            avviso("Conta iniziata");
            mostraScheda("inventario");
        } catch (e) { errore(e); }
    });
}

// Articoli attivi con una giacenza ma senza conta: sono quelli che la chiusura completa porta a zero
// (la stessa regola di chiudi_inventario)
async function nonContati(inv, contati) {
    const righe = await server.leggi("giacenze?select=quantita,articoli!inner(id,codice,descrizione,unita,reparti(numero_rt))"
                                     + "&quantita=neq.0&articoli.attivo=is.true");
    const fatti = new Set(contati.map((r) => r.articolo_id));
    return righe.filter((r) => !fatti.has(r.articoli.id) && (!inv.reparti || inv.reparti.includes(r.articoli.reparti?.numero_rt)))
        .map((r) => ({ articolo_id: r.articoli.id, codice: r.articoli.codice, descrizione: r.articoli.descrizione, unita: r.articoli.unita, giacenza: r.quantita }))
        .sort((x, y) => x.descrizione.localeCompare(y.descrizione, "it"));
}

async function vistaRiepilogoInventario(inv) {
    titolo("Controlla e chiudi", inv.descrizione);
    const radice = vista;
    vista.appendChild(caricamento());
    let righe, mancanti;
    try {
        righe = await server.leggi(`v_inventario_righe?inventario_id=eq.${inv.id}&order=descrizione`
                                   + "&select=articolo_id,codice,descrizione,unita,contato,giacenza_teorica,differenza");
        mancanti = await nonContati(inv, righe);
    } catch (e) { errore(e); return; }
    if (!attiva(radice)) return;
    vista.replaceChildren();
    const diverse = righe.filter((r) => r.differenza !== 0);
    const elenchi = {
        contati: { righe, vuoto: "Ancora nessuna conta" },
        differenze: { righe: diverse, vuoto: "Nessuna differenza" },
        mancanti: { righe: mancanti, vuoto: "Contato tutto: non manca niente" },
    };
    vista.appendChild(html(`
        <div class="filtri" role="tablist">
            <button data-elenco="contati"><b>${numero(righe.length)}</b><span>Contati</span></button>
            <button data-elenco="mancanti"><b>${numero(mancanti.length)}</b><span>Non contati</span></button>
            <button data-elenco="differenze"><b>${numero(diverse.length)}</b><span>Diversi da prima</span></button>
        </div>
        <input class="campo" id="filtro" type="search" placeholder="Cerca nell'elenco" autocomplete="off" style="margin:12px 0">
        <div id="righe-riepilogo"></div>`));
    const PASSO = 100;
    let quale = "contati", quante = PASSO;
    const zona = $("#righe-riepilogo", vista);
    const filtro = $("#filtro", vista);
    const mostraRighe = () => {
        radice.querySelectorAll("[data-elenco]").forEach((b) => b.classList.toggle("scelto", b.dataset.elenco === quale));
        const t = filtro.value.trim().toLowerCase();
        const lista = elenchi[quale].righe.filter((r) => !t || r.descrizione.toLowerCase().includes(t) || String(r.codice).toLowerCase().includes(t));
        if (!lista.length) { zona.replaceChildren(vuoto("inventario", t ? "Niente con questo nome" : elenchi[quale].vuoto)); return; }
        zona.replaceChildren(html(`<ul class="elenco">${lista.slice(0, quante).map((r) => quale === "mancanti" ? `
            <li class="riga-elenco conta"><div class="testo"><b>${esc(r.descrizione)}</b><small>${esc(r.codice)}</small></div>
                <span class="pastiglia neutra">aveva ${quantita(r.giacenza, r.unita)}</span></li>` : `
            <li class="riga-elenco conta toccabile" data-articolo="${esc(r.articolo_id)}"><div class="testo"><b>${esc(r.descrizione)}</b>
                <small>prima ${quantita(r.giacenza_teorica, r.unita)}</small></div>
                <span class="pastiglia ${r.differenza < 0 ? "meno" : r.differenza > 0 ? "piu" : "ok"}">${quantita(r.contato, r.unita)}</span></li>`).join("")}</ul>
            ${lista.length > quante ? `<div class="tasti"><button class="tasto contorno largo" id="altri">Mostra altri (${numero(lista.length - quante)})</button></div>` : ""}`));
        $("#altri", zona)?.addEventListener("click", () => { quante += PASSO; mostraRighe(); });
        zona.querySelectorAll("[data-articolo]").forEach((li) => li.addEventListener("click", () => conteDi(righe.find((r) => r.articolo_id === li.dataset.articolo))));
    };
    radice.querySelectorAll("[data-elenco]").forEach((b) => b.addEventListener("click", () => { quale = b.dataset.elenco; quante = PASSO; mostraRighe(); }));
    filtro.addEventListener("input", () => { quante = PASSO; mostraRighe(); });
    mostraRighe();

    // Chi ha contato quell'articolo, dove e quanto: si toglie la conta sbagliata
    async function conteDi(r) {
        let conte;
        try {
            conte = await server.leggi(`inventari_conte?inventario_id=eq.${inv.id}&articolo_id=eq.${r.articolo_id}&annullata=is.false&order=contata_at`
                                       + "&select=id,quantita,contata_at,operatore_id,operatori(nome)");
        } catch (e) { errore(e); return; }
        const f = apriFoglio(`<h2>${esc(r.descrizione)}</h2><div class="sotto">In tutto ${quantita(r.contato, r.unita)} · prima erano ${quantita(r.giacenza_teorica, r.unita)}</div>
            <ul class="elenco" style="margin-top:12px">${conte.map((c, i) => `
                <li class="riga-elenco"><div class="testo"><b>${quantita(c.quantita, r.unita)}</b>
                    <small>${[c.operatori?.nome, new Date(c.contata_at).toLocaleTimeString("it-IT", { hour: "2-digit", minute: "2-digit" })].filter(Boolean).map(esc).join(" · ")}</small></div>
                    ${c.operatore_id === server.utente || puo("amministratore", "responsabile")
                        ? `<button class="tasto pericolo" data-togli-conta="${i}">Togli</button>` : ""}</li>`).join("")}</ul>
            <div class="tasti"><button class="tasto contorno largo" id="chiudi-conte">Chiudi</button></div>`);
        f.querySelector("#chiudi-conte").addEventListener("click", () => chiudiFoglio());
        f.querySelectorAll("[data-togli-conta]").forEach((b) => b.addEventListener("click", async () => {
            try {
                await server.rpc("annulla_conta", { p_conta_id: conte[Number(b.dataset.togliConta)].id });
                chiudiFoglio();
                avviso("Conta tolta");
                ridisegna();
            } catch (e) { errore(e); }
        }));
    }

    if (!puo("amministratore", "responsabile")) return;
    const dove = inv.reparti ? "dei reparti scelti" : "del negozio";
    vista.appendChild(html(`
        <div class="sezione">Quando avete finito</div>
        <div class="scheda">
            <p class="sotto" style="margin-top:0">Le giacenze diventano quelle contate. Prima controlla che nessun palmare abbia conte in coda (in alto).</p>
            <div class="tasti in-colonna">
                <button class="tasto pieno largo" id="chiudi-tutto">Abbiamo contato tutto: azzera il resto</button>
                <button class="tasto contorno largo" id="chiudi-parte">Contata solo una parte: il resto resta com'è</button>
            </div>
        </div>`));
    $("#chiudi-tutto", vista).addEventListener("click", () => chiudi(true));
    $("#chiudi-parte", vista).addEventListener("click", () => chiudi(false));

    async function chiudi(azzera) {
        await coda.invia();
        if (coda.inAttesa) { avviso("Questo palmare ha conte non ancora inviate: aspetta la rete", "errore"); return; }
        if (coda.rifiutate.length) { avviso("Il server ha rifiutato delle registrazioni: guardale nel profilo in alto a destra", "errore"); return; }
        if (leggiDaSistemare().length) { avviso("Ci sono codici da sistemare: torna indietro e sistemali", "errore"); return; }
        // Nel frattempo gli altri palmari possono aver contato: si chiude sui numeri di adesso
        try {
            righe = await server.leggi(`v_inventario_righe?inventario_id=eq.${inv.id}&select=articolo_id`);
            mancanti = await nonContati(inv, righe);
        } catch (e) { errore(e); return; }
        if (azzera && !righe.length) { avviso("Non è stato contato ancora niente", "errore"); return; }
        if (!await conferma(azzera ? "Chiudere e azzerare il resto?" : "Chiudere la conta?",
            `<b>${numero(righe.length)}</b> articoli prendono la quantità contata.<br>`
            + (azzera ? `<b>${numero(mancanti.length)}</b> articoli ${dove} non contati <b>vanno a zero</b>.` : `<b>${numero(mancanti.length)}</b> non contati restano come sono.`)
            + `<br>Dopo si corregge solo con un'altra conta.`,
            { tasto: azzera ? "Chiudi e azzera" : "Chiudi", pericolo: true, spunta: azzera ? "Abbiamo contato tutto" : "" })) return;
        try {
            const r = await server.rpc("chiudi_inventario", { p_inventario_id: inv.id, p_azzera_non_contati: azzera });
            localStorage.removeItem("mdr.inventari");
            apriFoglio(`
                <div class="intestazione"><div class="bollo-icona verde">${icona("ok")}</div>
                    <div><h2>Conta chiusa</h2><div class="sotto">${esc(inv.descrizione)}</div></div></div>
                <div class="griglia-dati">
                    <div class="dato"><span>Contati</span><b>${numero(r.articoli_contati)}</b></div>
                    <div class="dato"><span>Cambiati</span><b>${numero(r.articoli_rettificati)}</b></div>
                    <div class="dato"><span>Messi a zero</span><b>${numero(r.articoli_azzerati)}</b></div>
                    <div class="dato ${r.valore_differenza < 0 ? "allarme" : ""}"><span>Differenza al costo</span><b>${euro(r.valore_differenza)}</b></div>
                </div>
                <div class="tasti"><button class="tasto pieno largo" id="fatto">Fatto</button></div>`);
            $("#fatto").addEventListener("click", () => { chiudiFoglio(); mostraScheda("inventario"); });
        } catch (e) { errore(e); }
    }
}

// ---------------------------------------------------------------------------------------
// Ricevimento merce
// ---------------------------------------------------------------------------------------
async function vistaRicevimenti() {
    titolo("Ricevimento merce", "Fatture dei fornitori da ricevere");
    const radice = vista;
    vista.appendChild(caricamento());
    let fatture;
    try {
        fatture = await server.leggi("v_fatture_passive_da_caricare?xml_scaricato=is.true&order=data.desc&limit=50");
    } catch (e) { errore(e); return; }
    if (!attiva(radice)) return;
    vista.replaceChildren();
    if (!fatture.length) { vista.appendChild(vuoto("camion", "Nessuna merce da ricevere", "Le fatture dei fornitori arrivano qui dallo SDI.")); return; }
    const ul = html(`<ul class="elenco"></ul>`).firstElementChild;
    for (const f of fatture) {
        const li = html(`<li class="riga-elenco toccabile">
            <div class="bollo-icona arancio">${icona("camion")}</div>
            <div class="testo"><b>${esc(f.fornitore || "Fornitore sconosciuto")}</b>
                <small>n. ${esc(f.numero)} · ${esc(new Date(f.data).toLocaleDateString("it-IT"))} · ${f.righe} righe${
                    f.carico_proposto_id ? ` · <b style="color:var(--arancio, #e65100)">in attesa di approvazione</b>` : ""}</small></div>
            <div class="num">${euro(f.totale)}</div>${icona("avanti")}</li>`).firstElementChild;
        li.addEventListener("click", () => mostra(vistaRicevimento, f));
        ul.appendChild(li);
    }
    vista.appendChild(ul);
}

async function vistaRicevimento(f) {
    titolo(`Fattura ${f.numero}`, f.fornitore || "");
    const testata = document.createElement("div");
    const tabella = document.createElement("div");
    vista.appendChild(testata);
    lettore(vista, async (testo) => {
        const a = await trovaArticolo(testo);
        if (!a) return;
        const r = righe.find((x) => x.articolo_id === a.id);
        const m = await chiediQuantita(a, {
            iniziale: "1", tasto: "Arrivati",
            nota: r ? `in fattura ${quantita(r.atteso, a.unita)}, già spuntati ${quantita(r.spuntato, a.unita)}` : "non in fattura" });
        if (!m) return;
        const p = { id: nuovoId(), fattura_passiva_id: f.id, articolo_id: a.id, quantita: m };
        try {
            const tot = await coda.esegui("registra_spunta", { p }, `Spunta ${a.descrizione}: ${quantita(m, a.unita)} (fatt. ${f.numero})`);
            if (tot === null) avviso("Senza rete: spunta in coda", "attenzione");
            else avviso(`${a.descrizione}: arrivati ${quantita(tot, a.unita)}`);
            await aggiorna();
        } catch (e) { errore(e); }
        aggiornaBarra();
    }, "Leggi gli articoli arrivati");
    vista.appendChild(tabella);

    let righe = [];
    async function aggiorna() {
        try {
            righe = await server.rpc("stato_ricevimento", { p_fattura_passiva_id: f.id });
        } catch (e) { errore(e); return; }
        const conArticolo = righe.filter((r) => r.articolo_id);
        const atteso = conArticolo.reduce((s, r) => s + r.atteso, 0);
        const arrivato = conArticolo.reduce((s, r) => s + Math.min(r.spuntato, r.atteso), 0);
        const pct = atteso ? Math.round(arrivato * 100 / atteso) : 0;
        testata.replaceChildren(html(`
            <div class="scheda">
                <div class="intestazione"><div class="bollo-icona arancio">${icona("camion")}</div>
                    <div style="flex:1"><h2>${esc(f.fornitore || "")}</h2><div class="sotto">Fattura ${esc(f.numero)} · ${pct}% arrivato</div></div></div>
                <div class="barra-avanzamento"><div style="width:${pct}%"></div></div>
            </div>`));
        tabella.replaceChildren(html(`
            <ul class="elenco">${righe.map((r) => `
                <li class="riga-elenco"><div class="testo"><b>${esc(r.descrizione)}</b>
                    <small>${r.articolo_id ? esc(r.codice) : "non in anagrafica"}${r.codice_fornitore ? ` · forn. ${esc(r.codice_fornitore)}` : ""}</small></div>
                    <span class="pastiglia ${r.differenza === 0 ? "ok" : r.differenza < 0 ? "meno" : "piu"}">${testoDaMillesimi(r.spuntato)} / ${testoDaMillesimi(r.atteso)}</span></li>`).join("")}</ul>
            <div class="tasti"><button class="tasto pieno largo" id="carica">${icona("scatola")}Invia per approvazione</button></div>`));
        $("#carica", tabella).addEventListener("click", carica);
    }

    async function carica() {
        const daCaricare = righe.filter((r) => r.articolo_id && r.spuntato > 0);
        if (!daCaricare.length) { avviso("Nessun articolo spuntato", "errore"); return; }
        const diverse = righe.filter((r) => r.differenza !== 0).length;
        if (!await conferma(`Inviare ${daCaricare.length} articoli per l'approvazione?`,
            (diverse ? `${diverse} righe non corrispondono alla fattura: si propone quanto è arrivato. ` : "Tutto corrisponde alla fattura. ")
            + "Le giacenze cambiano quando il carico viene approvato nella gestione.",
            { tasto: "Invia" })) return;
        try {
            await coda.invia();
            if (coda.inAttesa) { avviso("Ci sono spunte non ancora inviate", "errore"); return; }
            await server.rpc("proponi_carico", { p: {
                id: nuovoId(), origine: "ricevimento", fattura_passiva_id: f.id,
                righe: daCaricare.map((r) => ({ articolo_id: r.articolo_id, quantita: r.spuntato, atteso: r.atteso,
                                                costo_unitario: r.costo_unitario ?? 0, codice_fornitore: r.codice_fornitore })),
            } });
            avviso("Inviato per l'approvazione: le giacenze cambiano quando la gestione lo approva");
            mostraScheda("ricevimento");
        } catch (e) { errore(e); }
    }

    await aggiorna();
}

// ---------------------------------------------------------------------------------------
// Etichette
// ---------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------
// Carico merce senza fattura elettronica (DDT, merce portata dal fornitore): si leggono gli
// articoli, quelli che il gestionale non conosce si creano al volo, poi un carico unico
// (carico_magazzino). L'elenco resta nel palmare finché non si carica.
// ---------------------------------------------------------------------------------------
const CHIAVE_CARICO = "mdr.carico";
const leggiCarico = () => { try { return JSON.parse(localStorage.getItem(CHIAVE_CARICO)) || []; } catch { return []; } };
const salvaCarico = (righe) => localStorage.setItem(CHIAVE_CARICO, JSON.stringify(righe));
const centesimiDaTesto = (t) => { const m = millesimiDaTesto(String(t || "").replace("€", "").trim()); return m === null || m % 10 ? null : m / 10; };

async function vistaCarico() {
    titolo("Carico merce");
    const radice = vista;
    vista.appendChild(caricamento());
    let fornitori = [], reparti = [];
    try {
        [fornitori, reparti] = await Promise.all([
            server.leggi("fornitori?select=id,ragione_sociale&attivo=eq.true&order=ragione_sociale"),
            server.leggi("reparti?select=numero_rt,descrizione&order=numero_rt"),
        ]);
    } catch (e) { errore(e); return; }
    if (!attiva(radice)) return;
    vista.replaceChildren();

    const ultimo = localStorage.getItem("mdr.carico.fornitore") || "";
    vista.appendChild(html(`
        <div class="scheda">
            <label class="etichetta">Fornitore</label>
            <select class="campo" id="car-fornitore">
                <option value="">Scegli il fornitore…</option>
                ${fornitori.map((f) => `<option value="${esc(f.id)}" ${f.id === ultimo ? "selected" : ""}>${esc(f.ragione_sociale)}</option>`).join("")}
            </select>
            <label class="etichetta">Documento (DDT o fattura cartacea, facoltativo)</label>
            <input class="campo" id="car-doc" value="${esc(localStorage.getItem("mdr.carico.doc") || "")}" placeholder="es. DDT 125">
        </div>`));
    const selFornitore = $("#car-fornitore", vista);
    const campoDoc = $("#car-doc", vista);
    selFornitore.addEventListener("change", () => localStorage.setItem("mdr.carico.fornitore", selFornitore.value));
    campoDoc.addEventListener("change", () => localStorage.setItem("mdr.carico.doc", campoDoc.value.trim()));

    lettore(vista, async (testo) => {
        let a = await trovaArticolo(testo, { sconosciuto: true });
        if (a === NON_SI_SA) { avviso("Server non raggiungibile", "errore"); return; }
        if (a === SCONOSCIUTO) {
            if (!/^[0-9]{6,14}$/.test(testo)) { avviso(`Nessun articolo per "${testo}"`, "errore"); return; }
            a = await nuovoArticolo(testo, reparti, selFornitore.value || null);
        }
        if (!a) return;
        const righe = leggiCarico();
        const gia = righe.find((r) => r.articolo_id === a.id);
        const m = await chiediQuantita(a, {
            tasto: "Aggiungi",
            nota: `giacenza ${quantita(a.giacenza ?? 0, a.unita)}${gia ? ` · già nel carico ${quantita(gia.quantita, a.unita)}` : ""}` });
        if (!m) return;
        if (gia) gia.quantita += m;
        else righe.push({ articolo_id: a.id, codice: a.codice, descrizione: a.descrizione, unita: a.unita || "PZ",
                          quantita: m, costo: a.costo_ultimo ?? 0 });
        salvaCarico(righe);
        avviso(`${a.descrizione}: ${quantita(gia ? gia.quantita : m, a.unita)} da caricare`);
        disegnaRighe();
    }, "Leggi gli articoli arrivati");

    const elenco = document.createElement("div");
    vista.appendChild(elenco);
    function disegnaRighe() {
        const righe = leggiCarico();
        elenco.replaceChildren(html(`
            <div class="sezione">Da caricare${righe.length ? ` · ${righe.length} articoli` : ""}</div>
            ${righe.length ? `<ul class="elenco">${righe.map((r, i) => `
                <li class="riga-elenco"><div class="testo"><b>${esc(r.descrizione)}</b>
                    <small>${esc(r.codice)} · costo ${euro(r.costo)}</small></div>
                    <span class="pastiglia ok">${quantita(r.quantita, r.unita)}</span>
                    <button class="tasto-icona" data-togli="${i}" aria-label="Togli">${icona("chiudi")}</button></li>`).join("")}</ul>
            <div class="tasti"><button class="tasto pieno largo" id="car-carica">${icona("scatola")}Carica in magazzino</button></div>`
            : vuoto("scatola", "Nessun articolo", "Leggi i codici della merce arrivata: quelli nuovi si creano qui.").firstElementChild.outerHTML}`));
        elenco.querySelectorAll("[data-togli]").forEach((b) => b.addEventListener("click", () => {
            const r = leggiCarico();
            r.splice(Number(b.dataset.togli), 1);
            salvaCarico(r);
            disegnaRighe();
        }));
        const bCarica = $("#car-carica", elenco);
        if (bCarica) bCarica.addEventListener("click", carica);
    }

    async function carica() {
        const righe = leggiCarico();
        if (!selFornitore.value) { avviso("Scegli il fornitore", "errore"); selFornitore.focus(); return; }
        const fornitore = selFornitore.selectedOptions[0].textContent;
        // Merce senza fattura elettronica: si carica subito (l'approvazione serve alle fatture in entrata)
        if (!await conferma(`Caricare ${righe.length} articoli?`, `Fornitore ${esc(fornitore)}. Le giacenze aumentano subito.`, { tasto: "Carica" })) return;
        try {
            await server.rpc("carico_magazzino", { p: {
                fornitore_id: selFornitore.value,
                numero_esterno: campoDoc.value.trim() || null,
                note: "Carico dal palmare",
                righe: righe.map((r) => ({ articolo_id: r.articolo_id, quantita: r.quantita, costo_unitario: r.costo })),
            } });
            salvaCarico([]);
            localStorage.removeItem("mdr.carico.doc");
            campoDoc.value = "";
            avviso(`Merce caricata: ${righe.length} articoli`);
            sincronizzaArticoli(true);
            disegnaRighe();
        } catch (e) { errore(e); }
    }
    disegnaRighe();
}

// Articolo che il gestionale non conosce: si crea con descrizione, prezzo e reparto.
function nuovoArticolo(barcode, reparti, fornitoreId) {
    return new Promise((risolvi) => {
        const f = apriFoglio(`
            <h2>Articolo nuovo</h2>
            <div class="sotto">Il codice ${esc(barcode)} non è in anagrafica: crealo qui.</div>
            <form id="nuovo-art">
                <label class="etichetta">Descrizione</label>
                <input class="campo" name="descrizione" required minlength="3" autocapitalize="characters">
                <label class="etichetta">Prezzo di vendita (€, IVA inclusa)</label>
                <input class="campo" name="prezzo" inputmode="decimal" required placeholder="es. 3,90">
                <label class="etichetta">Reparto</label>
                <select class="campo" name="reparto">${reparti.map((r) => `<option value="${r.numero_rt}" ${String(r.numero_rt) === localStorage.getItem("mdr.ultimoReparto") ? "selected" : ""}>${esc(r.numero_rt)} · ${esc(r.descrizione)}</option>`).join("")}</select>
                <label class="etichetta">Costo d'acquisto (€ senza IVA, facoltativo)</label>
                <input class="campo" name="costo" inputmode="decimal" placeholder="es. 1,95">
                <div class="tasti">
                    <button class="tasto contorno" type="button" id="nuovo-annulla">Annulla</button>
                    <button class="tasto pieno" type="submit" id="nuovo-crea">Crea</button>
                </div>
            </form>`, () => risolvi(null));
        f.querySelector("#nuovo-annulla").addEventListener("click", () => chiudiFoglio());
        f.querySelector("[name=descrizione]").focus();
        f.querySelector("#nuovo-art").addEventListener("submit", async (ev) => {
            ev.preventDefault();
            const d = new FormData(ev.target);
            const prezzo = centesimiDaTesto(d.get("prezzo"));
            const costo = d.get("costo") ? centesimiDaTesto(d.get("costo")) : 0;
            if (!prezzo) { avviso("Prezzo non valido (es. 3,90)", "errore"); return; }
            if (costo === null) { avviso("Costo non valido (es. 1,95)", "errore"); return; }
            const p = { id: nuovoId(), barcode, descrizione: String(d.get("descrizione")).trim(), prezzo_vendita: prezzo,
                        numero_reparto: Number(d.get("reparto")), costo_ultimo: costo, fornitore_id: fornitoreId };
            try {
                const id = await server.rpc("crea_articolo", { p });
                chiusuraFoglio = null;
                chiudiFoglio();
                localStorage.setItem("mdr.ultimoReparto", String(p.numero_reparto));
                avviso(`Creato ${p.descrizione.toUpperCase()}`);
                risolvi({ id, numero_reparto: p.numero_reparto, codice: barcode, descrizione: p.descrizione.toUpperCase(), unita: "PZ",
                          prezzo_vendita: prezzo, costo_ultimo: costo, giacenza: 0 });
            } catch (e) { errore(e); }
        });
    });
}

async function vistaEtichette() {
    titolo("Etichette", "Cartellini da ristampare");
    const radice = vista;
    vista.appendChild(caricamento());
    let righe;
    try {
        righe = await server.leggi("v_etichette_da_stampare?order=richiesta_at");
    } catch (e) { errore(e); return; }
    if (!attiva(radice)) return;
    vista.replaceChildren();
    if (!righe.length) {
        vista.appendChild(vuoto("etichetta", "Nessuna etichetta da stampare", "Si richiedono dalla scheda Prezzi; i cambi di prezzo arrivano da soli."));
        return;
    }
    vista.appendChild(html(`<div class="sezione">${righe.length} da stampare · la stampa si fa dalla gestione</div>
        <ul class="elenco">${righe.map((r) => `
        <li class="riga-elenco"><div class="testo"><b>${esc(r.descrizione)}</b>
            <small>${r.motivo === "prezzo_cambiato" ? "prezzo cambiato" : "richiesta"}${r.richiesta_da ? ` da ${esc(r.richiesta_da)}` : ""}${r.note ? ` · ${esc(r.note)}` : ""}</small></div>
            <div class="num">${euro(r.prezzo_vendita)}</div></li>`).join("")}</ul>`));
}

// ---------------------------------------------------------------------------------------
// Avvio
// ---------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------
// Aggiornamenti (solo APK; il token serve solo con il repository privato: aggiornamenti.js)
// ---------------------------------------------------------------------------------------
let ultimoControllo = { quando: null, errore: null };

function statoAggiornamenti(pronta, apk) {
    if (!aggiornamenti.disponibile) return "versione web: si aggiorna dal server";
    if (apk) return `nuova app ${apk.versione} da installare`;
    if (pronta) return `versione ${pronta.versione} scaricata`;
    if (ultimoControllo.errore) return `ultimo controllo non riuscito: ${ultimoControllo.errore}`;
    if (ultimoControllo.quando) return `aggiornata · controllato alle ${ultimoControllo.quando.toLocaleTimeString("it-IT", { hour: "2-digit", minute: "2-digit" })}`;
    return "aggiornamenti automatici attivi";
}

let controlloInCorso = false;
async function controllaAggiornamenti(manuale = false) {
    if (!aggiornamenti.attivo || controlloInCorso) return;
    controlloInCorso = true;
    try {
        const r = await aggiornamenti.controlla();
        ultimoControllo = { quando: new Date(), errore: null };
        if (r?.tipo === "www") avviso(`Versione ${r.versione} scaricata: si applica alla prossima apertura dell'app`);
        else if (r?.tipo === "apk") avviso(`Nuova app ${r.versione}: installala dal profilo`, "attenzione");
        else if (manuale) avviso("Il palmare è aggiornato");
    } catch (e) {
        ultimoControllo = { quando: new Date(), errore: e.message || String(e) };
        if (manuale) avviso(ultimoControllo.errore, "errore");
    } finally {
        controlloInCorso = false;
    }
}

async function avvio() {
    // Una versione già scaricata si applica prima di mostrare qualsiasi cosa (la pagina si ricarica)
    if (await aggiornamenti.applicaPronta().catch(() => false)) return;
    await avvioApp();
    const esito = await aggiornamenti.conferma().catch(() => null);
    if (esito) avviso(esito.testo, esito.tipo);
    setTimeout(() => controllaAggiornamenti(), 5000);
}

async function avvioApp() {
    segnaRete(true);
    if (!server.configurato) {
        // Configurazione predefinita servita accanto all'app (versione web), se presente.
        try {
            const c = await (await fetch("config.json", { cache: "no-store" })).json();
            if (c.server && c.apikey) server.configura(c.server, c.apikey);
        } catch { /* nell'APK si configura dalla schermata Server */ }
    }
    if (!server.configurato) return schermoIntero(vistaConfigurazione);
    if (!server.collegato) return mostraAccesso();
    try {
        await caricaOperatore();
    } catch (e) {
        if (e.temporaneo && server.collegato) {
            // Senza rete (o col server che si sta accendendo) si lavora con l'ultimo operatore collegato: conte e spunte vanno in coda.
            try { Object.assign(stato, JSON.parse(localStorage.getItem("mdr.operatore")) || {}); } catch { /* niente */ }
            if (!stato.ruolo) return mostraAccesso();
        } else if (!server.collegato) {
            return mostraAccesso();
        }
    }
    if (!stato.ruolo) return mostraAccesso();
    entraNellApp();
    coda.invia().then(aggiornaBarra);
}

coda.alCambio = () => { aggiornaBarra(); document.dispatchEvent(new Event("coda")); };
setInterval(() => { if (server.collegato) coda.invia(); }, 20000);
setInterval(() => sincronizzaArticoli(), 5 * 60 * 1000);
setInterval(() => controllaAggiornamenti(), 4 * 60 * 60 * 1000);
window.addEventListener("online", () => coda.invia().then(aggiornaBarra));

if ("serviceWorker" in navigator && window.isSecureContext && !window.Capacitor) {
    navigator.serviceWorker.register("sw.js").catch(() => {});
}

avvio();
