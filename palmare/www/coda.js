// Coda delle registrazioni (conte e spunte) quando il Wi-Fi non c'è.
// Le RPC sono idempotenti sull'id generato dal palmare: reinviare non duplica.

import { nuovoId } from "./numeri.js";

const CHIAVE = "mdr.coda";

export class Coda {
    constructor(server, archivio = localStorage) {
        this.server = server;
        this.archivio = archivio;
        this.invioInCorso = null;
        this.alCambio = () => {};   // la coda è cambiata: numeri e segni sullo schermo
    }

    elementi() {
        try { return JSON.parse(this.archivio.getItem(CHIAVE) || "[]"); } catch { return []; }
    }

    _salva(lista) { this.archivio.setItem(CHIAVE, JSON.stringify(lista)); this.alCambio(); }

    get inAttesa() { return this.elementi().filter((e) => !e.rifiutata).length; }
    get rifiutate() { return this.elementi().filter((e) => e.rifiutata); }

    // Ogni attesa del server lascia passare altre registrazioni: la lista si rilegge sempre dopo, mai
    // si riscrive quella letta prima (una conta fatta in quel momento andrebbe persa).
    _accoda(elemento) {
        const lista = this.elementi();
        lista.push({ chiave: nuovoId(), creata: Date.now(), ...elemento });
        this._salva(lista);
    }

    _cambia(chiave, modifica) {
        const lista = this.elementi();
        const i = lista.findIndex((e) => e.chiave === chiave);
        if (i < 0) return;
        if (modifica) Object.assign(lista[i], modifica); else lista.splice(i, 1);
        this._salva(lista);
    }

    // Prova a inviare subito; se la rete non c'è resta in coda. Restituisce la risposta o null.
    async esegui(rpc, parametri, descrizione, altro = {}) {
        if (this.inAttesa) {
            // C'è già qualcosa in coda: si rispetta l'ordine.
            this._accoda({ rpc, parametri, descrizione, ...altro });
            this.invia();
            return null;
        }
        try {
            return await this.server.rpc(rpc, parametri);
        } catch (e) {
            if (!e.temporaneo) throw e;
            this._accoda({ rpc, parametri, descrizione, ...altro, errore: e.message });
            return null;
        }
    }

    // Invia in ordine; si ferma al primo errore temporaneo. Gli errori definitivi restano
    // nell'elenco come "rifiutata" per essere visti e tolti a mano. Se un invio è già in corso si
    // aspetta quello, poi si riprova se è rimasto qualcosa: alla fine si sa se la coda è vuota.
    async invia() {
        if (this.invioInCorso) {
            await this.invioInCorso;
            if (!this.inAttesa) return;
        }
        this.invioInCorso ??= this._invia().finally(() => { this.invioInCorso = null; });
        await this.invioInCorso;
    }

    async _invia() {
        for (;;) {
            const lista = this.elementi();
            if (lista.some((x) => !x.chiave)) {   // registrazioni messe in coda fino alla 1.4.0
                lista.forEach((x) => { x.chiave ??= nuovoId(); });
                this._salva(lista);
            }
            const e = lista.find((x) => !x.rifiutata);
            if (!e) return;
            try {
                await this.server.rpc(e.rpc, e.parametri);
                this._cambia(e.chiave, null);
            } catch (err) {
                if (err.temporaneo) { this._cambia(e.chiave, { errore: err.message }); return; }
                this._cambia(e.chiave, { rifiutata: true, errore: err.message });
            }
        }
    }

    togli(indice) {
        const lista = this.elementi();
        lista.splice(indice, 1);
        this._salva(lista);
    }
}
