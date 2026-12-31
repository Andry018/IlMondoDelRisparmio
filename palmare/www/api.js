// Collegamento al server del negozio (Supabase): login GoTrue e PostgREST.
// Contratto in docs/API.md.

export class ErroreServer extends Error {
    constructor(stato, codice, messaggio) {
        super(messaggio);
        this.stato = stato;        // HTTP; 0 = rete
        this.codice = codice;      // SQLSTATE di PostgREST, se c'è
    }
    // Da riprovare più tardi: rete assente, server in difficoltà, sessione scaduta.
    get temporaneo() {
        return this.stato === 0 || this.stato >= 500 || this.stato === 401;
    }
}

// Indirizzo del server come si scrive: "192.168.1.10" -> "http://192.168.1.10:8000" (porta del
// server del negozio); con http:// o la porta resta com'è. Vuoto se non sembra un indirizzo.
export function indirizzoServer(testo) {
    let t = String(testo || "").trim().replace(/\/+$/, "");
    if (!t) return "";
    if (!/^https?:\/\//i.test(t)) t = "http://" + t;
    let u;
    try { u = new URL(t); } catch { return ""; }
    if (!u.hostname || u.pathname !== "/" || u.search) return "";
    return `${u.protocol}//${u.hostname}:${u.port || "8000"}`;
}

// Chiave anon data dal server stesso (GET /mdr/presentazione, senza chiave: vedi il Caddyfile
// del server del negozio): chi configura il palmare scrive solo l'indirizzo.
export async function chiaveDalServer(url, rete = fetch, attesa = 6000) {
    const controllo = new AbortController();
    const timer = setTimeout(() => controllo.abort(), attesa);
    try {
        const r = await rete(`${url}/mdr/presentazione`, { signal: controllo.signal });
        if (!r.ok) throw new Error(`il server non si presenta (errore ${r.status})`);
        const o = await r.json();
        if (o.servizio !== "mondo-del-risparmio" || !o.anon_key) throw new Error("non è il server del negozio");
        return String(o.anon_key);
    } catch (e) {
        if (e.name === "AbortError" || e instanceof TypeError) throw new Error("server non raggiungibile");
        throw e;
    } finally {
        clearTimeout(timer);
    }
}

// Reti di casa e negozio più comuni, da provare quando l'indirizzo del server non si sa (o è cambiato):
// prima quella dell'ultimo server conosciuto.
export function retiDaProvare(url = "") {
    const m = /^https?:\/\/(\d{1,3}\.\d{1,3}\.\d{1,3})\.\d{1,3}(?::|$)/.exec(url);
    return [...new Set([...(m ? [m[1]] : []), "192.168.1", "192.168.0", "192.168.178", "192.168.8", "10.0.0"])];
}

// Cerca il server del negozio nella rete, come fanno le casse. chiedi(url) -> chiave, o un errore.
// Restituisce { url, chiave } o null.
export async function cercaServer(reti, chiedi, { insieme = 64, avanzamento = () => {} } = {}) {
    for (const rete of reti) {
        avanzamento(rete);
        let prossimo = 1, trovato = null;
        const operaio = async () => {
            while (!trovato && prossimo < 255) {
                const url = `http://${rete}.${prossimo++}:8000`;
                try {
                    const chiave = await chiedi(url);
                    if (chiave) trovato ??= { url, chiave };
                } catch { /* qui non c'è */ }
            }
        };
        await Promise.all(Array.from({ length: insieme }, operaio));
        if (trovato) return trovato;
    }
    return null;
}

const TIMEOUT_MS = 15000;

export class Server {
    constructor(archivio = localStorage) {
        this.archivio = archivio;
        this.url = (archivio.getItem("mdr.server") || "").replace(/\/+$/, "");
        this.apikey = archivio.getItem("mdr.apikey") || "";
        this.refresh = archivio.getItem("mdr.refresh") || "";
        this.utente = archivio.getItem("mdr.utente") || "";   // id dell'utente Auth (= operatori.id)
        this.nome = archivio.getItem("mdr.entrato") || this._nomeDiPrima();   // chi è entrato: rientra da solo
        this.rinnovo = null;            // rinnovo in corso: uno solo per tutte le richieste
        this.access = "";
        this.scadenza = 0;
        this.alCambioRete = () => {};   // true se il server ha risposto, false se non raggiungibile
    }

    get configurato() { return Boolean(this.url && this.apikey); }
    get collegato() { return Boolean(this.refresh || this.nome); }

    // Fino alla 1.4.0 il nome stava solo nei dati dell'operatore
    _nomeDiPrima() {
        if (!this.refresh) return "";
        try { return JSON.parse(this.archivio.getItem("mdr.operatore"))?.nome || ""; } catch { return ""; }
    }

    configura(url, apikey) {
        this.url = String(url || "").trim().replace(/\/+$/, "");
        this.apikey = String(apikey || "").trim();
        this.archivio.setItem("mdr.server", this.url);
        this.archivio.setItem("mdr.apikey", this.apikey);
    }

    async _fetch(metodo, percorso, corpo, autenticata) {
        const intestazioni = { apikey: this.apikey, "Content-Type": "application/json" };
        intestazioni.Authorization = `Bearer ${autenticata ? this.access : this.apikey}`;
        const ctrl = new AbortController();
        const timer = setTimeout(() => ctrl.abort(), TIMEOUT_MS);
        let risposta;
        try {
            risposta = await fetch(this.url + percorso, {
                method: metodo,
                headers: intestazioni,
                body: corpo === undefined ? undefined : JSON.stringify(corpo),
                signal: ctrl.signal,
            });
        } catch {
            this.alCambioRete(false);
            throw new ErroreServer(0, null, "Server non raggiungibile");
        } finally {
            clearTimeout(timer);
        }
        this.alCambioRete(true);
        const testo = await risposta.text();
        let dati = null;
        try { dati = testo ? JSON.parse(testo) : null; } catch { dati = testo; }
        if (!risposta.ok) {
            const msg = (dati && (dati.message || dati.error_description || dati.msg || dati.error)) || `Errore ${risposta.status}`;
            throw new ErroreServer(risposta.status, dati && dati.code, msg);
        }
        return dati;
    }

    _salvaToken(dati) {
        this.access = dati.access_token;
        this.scadenza = Date.now() + ((dati.expires_in || 3600) - 60) * 1000;
        if (dati.refresh_token) {
            this.refresh = dati.refresh_token;
            this.archivio.setItem("mdr.refresh", this.refresh);
        }
        if (dati.user && dati.user.id) {
            this.utente = dati.user.id;
            this.archivio.setItem("mdr.utente", this.utente);
        }
    }

    // Basta il nome, come in gestione e in cassa (server dalla 0.9.6)
    async accedi(nome) {
        const n = String(nome).trim();
        const dati = await this._fetch("POST", "/auth/v1/token?grant_type=pin", { nome: n }, false);
        this._salvaToken(dati);
        this.nome = n;
        this.archivio.setItem("mdr.entrato", n);
    }

    esci() {
        this.access = "";
        this.refresh = "";
        this.utente = "";
        this.nome = "";
        this.archivio.removeItem("mdr.entrato");
        this.archivio.removeItem("mdr.refresh");
        this.archivio.removeItem("mdr.utente");
    }

    // Il token di rinnovo vale una volta sola: due rinnovi insieme (menu, coda, archivio) o una risposta
    // persa col Wi-Fi lo bruciano. Perciò il rinnovo è uno per tutti e, se il server non lo accetta più,
    // si rientra col nome senza chiedere niente a nessuno.
    _token() {
        if (this.access && Date.now() < this.scadenza) return Promise.resolve();
        this.rinnovo ??= this._rinnova().finally(() => { this.rinnovo = null; });
        return this.rinnovo;
    }

    async _rinnova() {
        if (this.refresh) {
            try {
                this._salvaToken(await this._fetch("POST", "/auth/v1/token?grant_type=refresh_token",
                                                   { refresh_token: this.refresh }, false));
                return;
            } catch (e) {
                if (e.stato !== 400 && e.stato !== 401) throw e;
            }
        }
        if (!this.nome) { this.esci(); throw new ErroreServer(401, null, "Accesso richiesto"); }
        try {
            await this.accedi(this.nome);
        } catch (e) {
            // 400: quella persona non c'è più (o è stata disattivata). Il resto si riprova più tardi.
            if (e.stato === 400) { this.esci(); throw new ErroreServer(401, null, e.message); }
            throw e;
        }
    }

    async _chiedi(metodo, percorso, corpo) {
        await this._token();
        try {
            return await this._fetch(metodo, percorso, corpo, true);
        } catch (e) {
            if (e.stato !== 401) throw e;
            // Token non più buono prima del tempo (server reinstallato, orologio cambiato): una volta sola
            this.access = "";
            await this._token();
            return this._fetch(metodo, percorso, corpo, true);
        }
    }

    rpc(nome, parametri = {}) { return this._chiedi("POST", `/rest/v1/rpc/${nome}`, parametri); }

    leggi(percorso) { return this._chiedi("GET", `/rest/v1/${percorso}`); }
}
