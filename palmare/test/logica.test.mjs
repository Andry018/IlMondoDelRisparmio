// Test della logica del palmare senza browser:  node --test palmare/test
import { test } from "node:test";
import assert from "node:assert/strict";
import { euro, millesimiDaTesto, nuovoId, quantita, testoDaMillesimi } from "../www/numeri.js";
import { Coda } from "../www/coda.js";
import { filtraArticoli } from "../www/archivio.js";
import { ErroreServer, Server, cercaServer, indirizzoServer, chiaveDalServer, retiDaProvare } from "../www/api.js";

test("indirizzo del server come si scrive", () => {
    assert.equal(indirizzoServer("192.168.1.10"), "http://192.168.1.10:8000");
    assert.equal(indirizzoServer(" 192.168.1.10:8100/ "), "http://192.168.1.10:8100");
    assert.equal(indirizzoServer("http://server-negozio:8000"), "http://server-negozio:8000");
    assert.equal(indirizzoServer(""), "");
    assert.equal(indirizzoServer("http://192.168.1.10:8000/rest/v1"), "", "non è l'indirizzo del server");
});

test("chiave data dal server, senza copiarla", async () => {
    const finto = (stato, corpo) => async (url) => {
        assert.equal(url, "http://192.168.1.10:8000/mdr/presentazione");
        return { ok: stato === 200, status: stato, json: async () => corpo };
    };
    assert.equal(await chiaveDalServer("http://192.168.1.10:8000", finto(200, { servizio: "mondo-del-risparmio", anon_key: "eyJx" })), "eyJx");
    await assert.rejects(chiaveDalServer("http://192.168.1.10:8000", finto(200, { servizio: "altro" })), /non è il server del negozio/);
    await assert.rejects(chiaveDalServer("http://192.168.1.10:8000", finto(401, {})), /errore 401/);
    await assert.rejects(chiaveDalServer("http://192.168.1.10:8000", async () => { throw new TypeError("fetch failed"); }),
                         /non raggiungibile/);
});

// Archivio e server finti per l'accesso: risposte = [[pezzo dell'indirizzo, stato, corpo], …] in ordine
function serverConRisposte(iniziali, risposte) {
    const dati = new Map([["mdr.server", "http://s:8000"], ["mdr.apikey", "k"], ...Object.entries(iniziali)]);
    const s = new Server({ getItem: (k) => dati.get(k) ?? null, setItem: (k, v) => dati.set(k, v), removeItem: (k) => dati.delete(k) });
    const chieste = [];
    const rete = async (url, o) => {
        chieste.push([url.replace("http://s:8000", ""), o.body && JSON.parse(o.body), o.headers.Authorization]);
        await new Promise((r) => setTimeout(r, 5));
        const i = risposte.findIndex(([pezzo]) => url.includes(pezzo));
        if (i < 0) throw new Error(`richiesta inattesa: ${url}`);
        const [, stato, corpo] = risposte.splice(i, 1)[0];
        if (stato === 0) throw new TypeError("fetch failed");
        return new Response(JSON.stringify(corpo), { status: stato });
    };
    const con = async (fn) => {
        const vero = globalThis.fetch;
        globalThis.fetch = rete;
        try { return await fn(); } finally { globalThis.fetch = vero; }
    };
    return { s, dati, chieste, con };
}
const token = (n) => ({ access_token: `a${n}`, refresh_token: `r${n}`, expires_in: 3600, user: { id: "u" } });

test("si entra col solo nome, come in gestione", async () => {
    const { s, dati, chieste, con } = serverConRisposte({}, [["grant_type=pin", 200, token(1)]]);
    assert.equal(s.collegato, false);
    await con(() => s.accedi(" Mario "));
    assert.deepEqual(chieste[0].slice(0, 2), ["/auth/v1/token?grant_type=pin", { nome: "Mario" }]);
    assert.equal(s.utente, "u");
    assert.equal(s.collegato, true);
    assert.equal(dati.get("mdr.entrato"), "Mario");
    s.esci();
    assert.equal(s.collegato, false);
});

test("richieste insieme: il rinnovo dell'accesso è uno solo", async () => {
    // Il token di rinnovo vale una volta: due rinnovi insieme facevano ricomparire l'accesso
    const { s, chieste, con } = serverConRisposte({ "mdr.refresh": "r0", "mdr.entrato": "Mario" },
        [["refresh_token", 200, token(1)], ["/rest/v1/a", 200, []], ["/rest/v1/b", 200, []], ["/rest/v1/c", 200, []]]);
    await con(() => Promise.all([s.leggi("a"), s.leggi("b"), s.leggi("c")]));
    assert.equal(chieste.filter(([u]) => u.includes("/auth/")).length, 1);
});

test("sessione scaduta: si rientra da soli col nome", async () => {
    const { s, chieste, con } = serverConRisposte({ "mdr.refresh": "vecchio", "mdr.entrato": "Mario" },
        [["refresh_token", 400, { error_description: "Sessione scaduta" }], ["grant_type=pin", 200, token(2)], ["/rest/v1/x", 200, [1]]]);
    assert.deepEqual(await con(() => s.leggi("x")), [1]);
    assert.equal(chieste.at(-1)[2], "Bearer a2");
    assert.equal(s.collegato, true);
});

test("dalla 1.4.0: il nome si prende dall'operatore salvato", () => {
    const { s } = serverConRisposte({ "mdr.refresh": "r", "mdr.operatore": JSON.stringify({ ruolo: "magazziniere", nome: "Marco" }) }, []);
    assert.equal(s.nome, "Marco");
});

test("persona eliminata: si torna a scegliere chi si è; senza rete no", async () => {
    const via = serverConRisposte({ "mdr.refresh": "r", "mdr.entrato": "Mario" },
        [["refresh_token", 400, {}], ["grant_type=pin", 400, { error_description: "Nessun utente si chiama così" }]]);
    await assert.rejects(via.con(() => via.s.leggi("x")), (e) => e.stato === 401);
    assert.equal(via.s.collegato, false);
    const muto = serverConRisposte({ "mdr.refresh": "r", "mdr.entrato": "Mario" }, [["refresh_token", 0]]);
    await assert.rejects(muto.con(() => muto.s.leggi("x")), (e) => e.stato === 0);
    assert.equal(muto.s.collegato, true);
});

test("token rifiutato prima del tempo: se ne chiede un altro una volta sola", async () => {
    const { s, con } = serverConRisposte({ "mdr.refresh": "r0", "mdr.entrato": "Mario" },
        [["refresh_token", 200, token(1)], ["/rest/v1/x", 401, { message: "JWT expired" }], ["refresh_token", 200, token(2)], ["/rest/v1/x", 200, [7]]]);
    assert.deepEqual(await con(() => s.leggi("x")), [7]);
});

test("cerca il server nella rete, anche se ha cambiato indirizzo", async () => {
    assert.deepEqual(retiDaProvare("http://192.168.5.20:8000").slice(0, 3), ["192.168.5", "192.168.1", "192.168.0"]);
    assert.equal(retiDaProvare("http://server-negozio:8000")[0], "192.168.1");
    const chiedi = async (url) => { if (url !== "http://192.168.0.77:8000") throw new Error("no"); return "chiave"; };
    assert.deepEqual(await cercaServer(["192.168.1", "192.168.0"], chiedi), { url: "http://192.168.0.77:8000", chiave: "chiave" });
    assert.equal(await cercaServer(["192.168.1"], chiedi), null);
});

test("ricerca nell'archivio del palmare (senza rete)", () => {
    const articoli = [
        { id: "1", codice: "DET-001", descrizione: "Detersivo lavatrice 2 L", unita: "PZ", prezzo_vendita: 499,
          numero_reparto: 1, barcode: ["8001111000017"], attivo: true },
        { id: "2", codice: "SPU-010", descrizione: "Spugne cucina conf. 3", unita: "PZ", prezzo_vendita: 149,
          numero_reparto: 1, barcode: [], attivo: true },
        { id: "3", codice: "DET-OLD", descrizione: "Detersivo vecchio", unita: "PZ", prezzo_vendita: 1,
          numero_reparto: 1, barcode: [], attivo: false },
        { id: "4", codice: "LAV-9", descrizione: "Pastiglie lavastoviglie detersivo", unita: "PZ", prezzo_vendita: 799,
          numero_reparto: 1, barcode: [], attivo: true },
    ];
    const perBarcode = filtraArticoli(articoli, "8001111000017");
    assert.deepEqual(perBarcode.map((a) => [a.id, a.trovato_per, a.offline, a.giacenza]), [["1", "barcode", true, null]]);
    assert.deepEqual(filtraArticoli(articoli, "spu-010").map((a) => a.id), ["2"], "codice, maiuscole indifferenti");
    // descrizione: attivi prima, poi chi inizia con il testo
    assert.deepEqual(filtraArticoli(articoli, "detersivo").map((a) => a.id), ["1", "4", "3"]);
    assert.deepEqual(filtraArticoli(articoli, "de"), [], "meno di 3 caratteri");
    assert.deepEqual(filtraArticoli(articoli, "  "), []);
    assert.equal(filtraArticoli(articoli, "detersivo", 1).length, 1, "limite");
});

test("quantità da testo, senza virgola mobile", () => {
    assert.equal(millesimiDaTesto("2"), 2000);
    assert.equal(millesimiDaTesto("1,5"), 1500);
    assert.equal(millesimiDaTesto("1.5"), 1500);
    assert.equal(millesimiDaTesto("0,350"), 350);
    assert.equal(millesimiDaTesto(" 12 "), 12000);
    assert.equal(millesimiDaTesto("0,1"), 100);
    assert.equal(millesimiDaTesto("1,2345"), null, "più di 3 decimali");
    assert.equal(millesimiDaTesto("-1"), null);
    assert.equal(millesimiDaTesto("abc"), null);
    assert.equal(millesimiDaTesto(""), null);
    assert.equal(millesimiDaTesto("1,2,3"), null);
});

test("testo da quantità e formati", () => {
    assert.equal(testoDaMillesimi(1500), "1,5");
    assert.equal(testoDaMillesimi(2000), "2");
    assert.equal(testoDaMillesimi(350), "0,35");
    assert.equal(testoDaMillesimi(-1500), "-1,5");
    assert.equal(testoDaMillesimi(0), "0");
    assert.equal(quantita(1500, "KG"), "1,5 kg");
    assert.equal(quantita(3000), "3 pz");
    assert.equal(euro(1250), "12,50 €");
    assert.equal(euro(5), "0,05 €");
    assert.equal(euro(-330), "-3,30 €");
    assert.equal(euro(123456789), "1.234.567,89 €");
    assert.equal(euro(null), "—");
});

test("id v4 senza crypto.randomUUID", () => {
    const ids = new Set(Array.from({ length: 500 }, nuovoId));
    assert.equal(ids.size, 500);
    for (const id of ids) assert.match(id, /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/);
});

class ArchivioFinto {
    constructor() { this.dati = {}; }
    getItem(k) { return k in this.dati ? this.dati[k] : null; }
    setItem(k, v) { this.dati[k] = String(v); }
    removeItem(k) { delete this.dati[k]; }
}

class ServerFinto {
    constructor() { this.chiamate = []; this.esito = () => 1000; }
    async rpc(nome, parametri) {
        this.chiamate.push([nome, parametri.p.id]);
        const r = this.esito(nome, parametri);
        if (r instanceof Error) throw r;
        return r;
    }
}

test("coda: senza rete conserva, poi invia in ordine", async () => {
    const s = new ServerFinto();
    const c = new Coda(s, new ArchivioFinto());
    s.esito = () => new ErroreServer(0, null, "Server non raggiungibile");
    assert.equal(await c.esegui("registra_conta", { p: { id: "a" } }, "A"), null);
    // con qualcosa in coda la nuova registrazione si accoda, per non scavalcare l'ordine
    assert.equal(await c.esegui("registra_conta", { p: { id: "b" } }, "B"), null);
    assert.equal(c.inAttesa, 2);

    s.esito = () => 1000;
    s.chiamate = [];
    await c.invia();
    assert.deepEqual(s.chiamate.map((x) => x[1]), ["a", "b"]);
    assert.equal(c.inAttesa, 0);
});

test("coda: errore definitivo messo da parte, la coda prosegue", async () => {
    const s = new ServerFinto();
    const c = new Coda(s, new ArchivioFinto());
    s.esito = () => new ErroreServer(503, null, "Service Unavailable");
    await c.esegui("registra_conta", { p: { id: "x" } }, "X");
    await c.esegui("registra_conta", { p: { id: "y" } }, "Y");
    s.esito = (_, p) => (p.p.id === "x" ? new ErroreServer(400, "P0001", "Nessun inventario aperto") : 2000);
    await c.invia();
    assert.equal(c.inAttesa, 0);
    assert.equal(c.rifiutate.length, 1);
    assert.equal(c.rifiutate[0].errore, "Nessun inventario aperto");
    c.togli(0);
    assert.equal(c.elementi().length, 0);
});

test("coda: errore definitivo subito al primo invio arriva all'interfaccia", async () => {
    const s = new ServerFinto();
    const c = new Coda(s, new ArchivioFinto());
    s.esito = () => new ErroreServer(400, "P0001", "Articolo fuori dai reparti di questo inventario");
    await assert.rejects(c.esegui("registra_conta", { p: { id: "z" } }, "Z"), /fuori dai reparti/);
    assert.equal(c.elementi().length, 0);
});

test("coda: sessione scaduta (401) è temporanea", async () => {
    const s = new ServerFinto();
    const c = new Coda(s, new ArchivioFinto());
    s.esito = () => new ErroreServer(401, null, "Accesso richiesto");
    assert.equal(await c.esegui("registra_spunta", { p: { id: "k" } }, "K"), null);
    assert.equal(c.inAttesa, 1);
});

test("coda: una conta fatta mentre si sta inviando non va persa", async () => {
    const s = new ServerFinto();
    const c = new Coda(s, new ArchivioFinto());
    s.esito = () => new ErroreServer(0, null, "Server non raggiungibile");
    await c.esegui("registra_conta", { p: { id: "a" } }, "A");
    s.chiamate = [];
    // Il server risponde piano: intanto se ne conta un'altra
    s.rpc = async (nome, parametri) => { await new Promise((r) => setTimeout(r, 20)); s.chiamate.push(parametri.p.id); return 1; };
    const invio = c.invia();
    await new Promise((r) => setTimeout(r, 5));
    assert.equal(await c.esegui("registra_conta", { p: { id: "b" } }, "B"), null);
    await invio;
    await c.invia();
    assert.deepEqual(s.chiamate, ["a", "b"]);
    assert.equal(c.elementi().length, 0);
});

test("coda: due conte insieme senza rete restano tutte e due", async () => {
    const s = new ServerFinto();
    const c = new Coda(s, new ArchivioFinto());
    s.rpc = async () => { await new Promise((r) => setTimeout(r, 10)); throw new ErroreServer(0, null, "Server non raggiungibile"); };
    await Promise.all([c.esegui("registra_conta", { p: { id: "a" } }, "A"), c.esegui("registra_conta", { p: { id: "b" } }, "B")]);
    assert.deepEqual(c.elementi().map((e) => e.parametri.p.id), ["a", "b"]);
});

test("coda della 1.4.0 (senza chiave) si invia lo stesso", async () => {
    const archivio = new ArchivioFinto();
    archivio.setItem("mdr.coda", JSON.stringify([{ rpc: "registra_conta", parametri: { p: { id: "v" } }, descrizione: "V", creata: 1 }]));
    const s = new ServerFinto();
    const c = new Coda(s, archivio);
    await c.invia();
    assert.deepEqual(s.chiamate, [["registra_conta", "v"]]);
    assert.equal(c.elementi().length, 0);
});
