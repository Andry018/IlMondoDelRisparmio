#!/usr/bin/env python3
"""Connettore SDI: porta le fatture del negozio a Openapi o ad Aruba e ne riporta lo stato.

Gira sul server del negozio (systemd timer o --continuo). Solo libreria standard.

Un ciclo:
  1. invii rimasti a metà: cerca la fattura su Openapi per numero e data; se c'è
     registra la risposta, altrimenti la rimette in coda (nessun doppio invio);
  2. fatture in coda: POST /IT-invoices_validate, poi POST /IT-invoices;
  3. fatture inviate: GET /IT-invoices/{id} finché lo stato non è definitivo;
  4. fatture passive: GET /IT-invoices?direction=incoming degli ultimi giorni.

Con Aruba (classe Aruba) i passi sono gli stessi, sui suoi web service: upload, ricerca delle
fatture inviate e ricevute. Le sue risposte si traducono qui nella forma di quelle di Openapi.

Tutta la logica sugli stati sta nel database (funzioni sdi_*): qui solo HTTP.

Token e ambiente Openapi: quelli salvati dalla gestione (scheda Fatture, "Collega le fatture"),
letti a ogni ciclo con sdi_configurazione(); se la gestione non ne ha salvato nessuno, quelli
delle variabili d'ambiente (OPENAPI_TOKEN, OPENAPI_URL). Senza token il connettore resta acceso
in attesa. A fine ciclo registra l'esito (sdi_registra_ciclo) per la gestione. Vedi README.md.
"""

import argparse
import base64
import binascii
import datetime as dt
import json
import logging
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from collections import deque

log = logging.getLogger("connettore_sdi")

TIMEOUT = 60  # secondi per ogni richiesta HTTP

# Risposte di Openapi che dipendono da token o configurazione, non dalla fattura:
# 401/403 token scaduto o senza scope, 404 "Fiscal ID not found or not registered".
CONFIGURAZIONE_RIFIUTATA = (401, 403, 404)

URL_AMBIENTE = {"prova": "https://test.invoice.openapi.com", "produzione": "https://invoice.openapi.com"}
URL_ARUBA = {"prova": ("https://demoauth.fatturazioneelettronica.aruba.it", "https://demows.fatturazioneelettronica.aruba.it"),
             "produzione": ("https://auth.fatturazioneelettronica.aruba.it", "https://ws.fatturazioneelettronica.aruba.it")}
# Credito e contatori dell'account (solo con email + APIKey, Basic auth)
URL_OAUTH = {"prova": "https://test.oauth.openapi.com", "produzione": "https://oauth.openapi.com"}

MESSAGGIO_RIFIUTO = {
    401: "Openapi rifiuta il token (scaduto o revocato): ricollegare l'account dalla gestione",
    403: "Il token Openapi non ha i permessi per le fatture: ricollegare l'account dalla gestione",
    404: "Partita IVA non registrata su Openapi: completare la configurazione dell'azienda (Collega Openapi)",
}


class ErroreHttp(Exception):
    """Risposta HTTP non 2xx. status è None per errori di rete."""

    def __init__(self, status, messaggio, corpo=None):
        super().__init__(messaggio)
        self.status = status
        self.messaggio = messaggio
        self.corpo = corpo or {}   # JSON della risposta, se era un oggetto


def richiesta(metodo, url, intestazioni, corpo=None, grezza=False):
    """Esegue la richiesta e restituisce il JSON della risposta (None se vuota),
    oppure i byte così come arrivano se grezza=True."""
    req = urllib.request.Request(url, data=corpo, method=metodo, headers=intestazioni)
    try:
        with urllib.request.urlopen(req, timeout=TIMEOUT) as r:
            dati = r.read()
    except urllib.error.HTTPError as e:
        testo = e.read().decode("utf-8", errors="replace")
        try:
            corpo = json.loads(testo)
        except ValueError:
            corpo = None
        raise ErroreHttp(e.code, messaggio_errore(testo) or f"HTTP {e.code}",
                         corpo if isinstance(corpo, dict) else None) from None
    except (urllib.error.URLError, TimeoutError, OSError) as e:
        raise ErroreHttp(None, f"Errore di rete: {e}") from None
    if grezza:
        return dati
    testo = dati.decode("utf-8")
    return json.loads(testo) if testo.strip() else None


def estrai_xml(dati):
    """Testo dell'XML FatturaPA da ciò che restituisce Openapi: XML semplice, XML in base64
    o file firmato .p7m (l'XML è contenuto, intero, dentro la busta della firma).
    Decodifica secondo la codifica dichiarata (spesso windows-1252 nelle fatture dei fornitori)."""
    for _ in range(3):   # Aruba può restituire un base64 dentro l'altro
        if b"<" in dati[:200]:
            break
        try:
            dati = base64.b64decode(b"".join(dati.split()), validate=True)
        except (binascii.Error, ValueError):
            break
    inizio = dati.find(b"<?xml")
    if inizio < 0:
        inizio = dati.find(b"<")
    fine = dati.rfind(b"FatturaElettronica>")
    if inizio < 0 or fine < 0:
        raise ValueError("XML FatturaPA non trovato nella risposta")
    xml = dati[inizio:fine + len(b"FatturaElettronica>")]
    m = re.match(rb'<\?xml[^>]*encoding=["\']([A-Za-z0-9._-]+)["\']', xml)
    codifica = m.group(1).decode() if m else "utf-8"
    try:
        return xml.decode(codifica)
    except (LookupError, UnicodeDecodeError):
        return xml.decode("utf-8", errors="replace")


def messaggio_errore(testo):
    """Estrae il messaggio dai corpi di errore di Openapi e PostgREST."""
    try:
        j = json.loads(testo)
    except ValueError:
        return testo.strip()[:500]
    if isinstance(j, dict):
        return str(j.get("message") or j.get("error") or j)[:500]
    return str(j)[:500]


class Supabase:
    """Chiamate alle funzioni sdi_* con la service_role key."""

    def __init__(self, url, chiave, chiave_ingresso=None):
        # chiave_ingresso: la chiave che controlla l'ingresso (apikey). Su Supabase va bene anche la
        # service_role; il server nativo su Windows (Caddy) accetta solo la chiave anon.
        self.url = url.rstrip("/")
        self.intestazioni = {
            "apikey": chiave_ingresso or chiave,
            "Authorization": f"Bearer {chiave}",
            "Content-Type": "application/json",
        }

    def rpc(self, nome, parametri=None):
        corpo = json.dumps(parametri or {}).encode("utf-8")
        return richiesta("POST", f"{self.url}/rest/v1/rpc/{nome}", self.intestazioni, corpo)


class Openapi:
    def __init__(self, url, token):
        self.url = url.rstrip("/")
        self.token = token

    def _intestazioni(self, tipo="application/json"):
        return {"Authorization": f"Bearer {self.token}", "Content-Type": tipo, "Accept": "application/json"}

    def valida(self, xml):
        return richiesta("POST", f"{self.url}/IT-invoices_validate",
                         self._intestazioni("application/xml"), xml.encode("utf-8"))

    def invia(self, xml):
        return richiesta("POST", f"{self.url}/IT-invoices",
                         self._intestazioni("application/xml"), xml.encode("utf-8"))

    def fattura(self, openapi_id):
        return richiesta("GET", f"{self.url}/IT-invoices/{urllib.parse.quote(openapi_id)}",
                         self._intestazioni())

    def xml_fattura(self, openapi_id):
        # Openapi restituisce l'XML originale quando la richiesta ha Content-Type application/xml
        # (con Accept restituisce comunque il JSON: verificato sul sandbox).
        return richiesta("GET", f"{self.url}/IT-invoices/{urllib.parse.quote(openapi_id)}",
                         {"Authorization": f"Bearer {self.token}", "Content-Type": "application/xml"},
                         grezza=True)

    def elenco(self, **filtri):
        query = urllib.parse.urlencode({k: v for k, v in filtri.items() if v is not None})
        return richiesta("GET", f"{self.url}/IT-invoices?{query}", self._intestazioni())

    def cerca(self, partita_iva, numero, data):
        """La fattura con quel numero e quella data, se Openapi l'ha ricevuta."""
        trovate = self.elenco(fiscal_id=partita_iva, direction="outgoing",
                              document_number=numero, issue_date=data).get("data") or []
        return trovate[0] if trovate else None

    def in_pausa(self):
        return False

    def motivo_rifiuto(self, e):
        return MESSAGGIO_RIFIUTO.get(e.status, f"Openapi rifiuta la configurazione (HTTP {e.status})")


class Aruba:
    """Web service di Aruba Fatturazione Elettronica (utenze Premium, o base con delega).
    https://fatturazioneelettronica.aruba.it/apidoc/docs.html

    Le fatture si riconoscono dal nome del file che assegna Aruba. ErroreHttp.status segue le stesse
    regole di Openapi: 422 fattura da correggere, 401/403 accesso o abbonamento da sistemare, None
    esito sconosciuto (la fattura si cerca prima di reinviarla), il resto si riprova più tardi."""

    # Controlli sincroni dell'upload che dipendono dalla fattura
    DA_CORREGGERE = ("0002", "0033", "0092", "0094", "0096", "0098")
    # Stato di Aruba -> (stato, notifica SDI). Per i privati "non consegnata" è definitivo: la fattura è
    # emessa e il cliente la trova nel cassetto fiscale. Per la PA (FPA12) si aspetta la risposta.
    STATI = {
        "presa in carico": ("NEW", ""), "inviata": ("NEW", ""),
        "errore elaborazione": ("ERROR", ""), "scartata": ("ERROR", "NS"),
        "non consegnata": ("DONE", "MC"), "recapito impossibile": ("DONE", "AT"), "consegnata": ("DONE", "RC"),
        "accettata": ("DONE", "NE"), "rifiutata": ("ERROR", "NE"), "decorrenza termini": ("DONE", "DT"),
    }
    NUMERI_STATO = ("presa in carico", "errore elaborazione", "inviata", "scartata", "non consegnata",
                    "recapito impossibile", "consegnata", "accettata", "rifiutata", "decorrenza termini")

    def __init__(self, utente, password, partita_iva, ambiente="produzione", versione=None, url=None,
                 orologio=time.monotonic, dormi=time.sleep):
        self.url_accesso, self.url = (u.rstrip("/") for u in (url or URL_ARUBA[ambiente]))
        self.utente = utente
        self.password = password
        self.partita_iva = partita_iva
        self.versione = versione      # quando è stata salvata la configurazione: se cambia si riprova l'accesso
        self.token = None
        self.orologio, self.dormi = orologio, dormi
        self._rinnovo, self._scade, self._rinnovo_scade = None, 0, 0
        self._ultimo_accesso = None
        self._rifiutato = None        # accesso rifiutato: non si insiste, si rischia il blocco dell'utenza
        self._pausa_fino = 0
        self._ricerche = {"in": deque(), "out": deque()}

    # Accesso ---------------------------------------------------------------------
    def _accedi(self):
        """Token valido 30 minuti, rinnovabile entro 60. Aruba accetta un accesso al minuto."""
        adesso = self.orologio()
        if self.token and adesso < self._scade:
            return
        if self._rifiutato:
            raise ErroreHttp(401, self._rifiutato)
        if self._ultimo_accesso is not None and adesso - self._ultimo_accesso < 61:
            raise ErroreHttp(503, "Aruba: accesso già provato da meno di un minuto, si riprova al prossimo giro")
        rinnova = self._rinnovo and adesso < self._rinnovo_scade
        try:
            r = self._chiedi_token({"grant_type": "refresh_token", "refresh_token": self._rinnovo} if rinnova else
                                   {"grant_type": "password", "username": self.utente, "password": self.password})
        except ErroreHttp as e:
            self.token = self._rinnovo = None
            if e.status in (400, 401) and rinnova:
                raise ErroreHttp(503, "Aruba: accesso scaduto, si rientra al prossimo giro") from None
            if e.status in (400, 401):
                self._rifiutato = "Aruba rifiuta nome utente o password: ricollegare Aruba dalla gestione"
                raise ErroreHttp(401, self._rifiutato) from None
            if e.status == 403:
                raise
            raise ErroreHttp(503, f"Accesso ad Aruba non riuscito: {e.messaggio}") from None
        if not (r or {}).get("access_token"):
            raise ErroreHttp(503, "Accesso ad Aruba non riuscito: risposta senza token")
        self.token = r["access_token"]
        self._rinnovo = r.get("refresh_token")
        durata = int(r.get("expires_in") or 1800)
        self._scade = adesso + max(60, durata - 120)
        self._rinnovo_scade = adesso + durata + 1500

    def _chiedi_token(self, campi):
        self._ultimo_accesso = self.orologio()
        # Mai nell'indirizzo: nome utente e password vanno nel corpo della richiesta
        return richiesta("POST", f"{self.url_accesso}/auth/signin",
                         {"Content-Type": "application/x-www-form-urlencoded;charset=UTF-8", "Accept": "application/json"},
                         urllib.parse.urlencode(campi).encode("utf-8"))

    def _chiama(self, metodo, percorso, parametri=None, corpo=None):
        self._accedi()
        indirizzo = self.url + percorso
        if parametri:
            indirizzo += "?" + urllib.parse.urlencode({k: v for k, v in parametri.items() if v is not None})
        dati = json.dumps(corpo).encode("utf-8") if corpo is not None else None
        intestazioni = {"Authorization": f"Bearer {self.token}", "Accept": "application/json",
                        "Content-Type": "application/json;charset=UTF-8"}
        try:
            return richiesta(metodo, indirizzo, intestazioni, dati) or {}
        except ErroreHttp as e:
            if e.status == 401:   # token non più valido (non la password): si rientra al prossimo giro
                self.token = None
                raise ErroreHttp(503, "Aruba: accesso scaduto, si riprova al prossimo giro") from None
            raise

    def _ricerca(self, verso, metodo, **parametri):
        """GET di ricerca: Aruba ne accetta 12 al minuto per tipo, qui al massimo 10."""
        fatte = self._ricerche[verso]
        adesso = self.orologio()
        while fatte and adesso - fatte[0] >= 60:
            fatte.popleft()
        if len(fatte) >= 10:
            self.dormi(60 - (adesso - fatte[0]) + 0.5)
            fatte.popleft()
        fatte.append(self.orologio())
        r = self._chiama("GET", f"/services/invoice/{verso}/{metodo}", parametri)
        if (r.get("errorCode") or "0000") != "0000":
            raise ErroreHttp(503, f"Aruba {r['errorCode']}: {r.get('errorDescription') or 'ricerca non riuscita'}")
        return r

    def _elenco(self, verso, dal):
        negozio = "Sender" if verso == "out" else "Receiver"
        pagina = 1
        while pagina <= 20:
            r = self._ricerca(verso, "findByUsername", username=self.utente, page=pagina, size=100, startDate=dal,
                              **{f"country{negozio}": "IT", f"vatcode{negozio}": self.partita_iva or None})
            yield from r.get("content") or []
            if r.get("last", True) or pagina >= int(r.get("totalPages") or 1):
                return
            pagina += 1

    # Ciclo attivo ------------------------------------------------------------------
    def _risposta(self, f):
        """Una fattura di Aruba nella forma delle risposte di Openapi."""
        dettaglio = (f.get("invoices") or [{}])[0]
        stato = str(dettaglio.get("status") or "").strip().lower()
        if stato.isdigit() and 1 <= int(stato) <= len(self.NUMERI_STATO):
            stato = self.NUMERI_STATO[int(stato) - 1]
        esito, notifica = self.STATI.get(stato, ("NEW", ""))
        if f.get("invoiceType") == "FPA12" and stato in ("non consegnata", "consegnata"):
            esito = "NEW"
        messaggio = dettaglio.get("statusDescription") or stato.capitalize()
        if stato in ("non consegnata", "recapito impossibile") and esito == "DONE":
            messaggio = "Emessa ma non recapitata: il cliente la trova nel cassetto fiscale, avvisarlo"
        return {"id": f["filename"], "state": esito, "direction": "outgoing",
                "details": {"sdi_id": f.get("idSdi"), "sdi_status": notifica or None, "sdi_message": messaggio,
                            "sdi_filename": f["filename"]}}

    def valida(self, xml):
        return {"data": {"valid": True}}   # i controlli li fa l'upload, prima di prenderla in carico

    def invia(self, xml):
        self._accedi()   # se non si entra non è partito niente: l'errore non è "esito sconosciuto"
        try:
            r = self._chiama("POST", "/services/invoice/upload",
                             corpo={"dataFile": base64.b64encode(xml.encode("utf-8")).decode("ascii")})
        except ErroreHttp as e:
            if e.status == 429:
                # Ogni tentativo durante il blocco lo allunga: si sta fermi un'ora
                self._pausa_fino = self.orologio() + 3660
                raise ErroreHttp(429, "Aruba: troppe fatture inviate, si riprende tra un'ora") from None
            if e.status == 413:
                raise ErroreHttp(422, "Fattura troppo grande per Aruba (massimo 5 MB)") from None
            if not e.corpo.get("errorCode"):
                if e.status is None or (e.status >= 500 and e.status != 503):
                    raise ErroreHttp(None, e.messaggio) from None   # potrebbe averla presa
                raise ErroreHttp(503, e.messaggio) if e.status in (400, 404) else e
            r = e.corpo
        codice = r.get("errorCode") or "0000"
        if codice == "0000" and r.get("uploadFileName"):
            return {"data": {"id": r["uploadFileName"], "state": "NEW", "direction": "outgoing",
                             "details": {"sdi_message": "Presa in carico da Aruba", "sdi_filename": r["uploadFileName"]}}}
        messaggio = f"Aruba {codice}: {r.get('errorDescription') or 'fattura non accettata'}"
        if codice == "0034":   # già ricevuta: forse l'invio di prima era riuscito
            try:
                trovata = self.cerca(self.partita_iva, re.search(r"<Numero>([^<]+)</Numero>", xml).group(1),
                                     re.search(r"<Data>([^<]+)</Data>", xml).group(1))
            except ErroreHttp as e:
                raise ErroreHttp(None, e.messaggio) from None
            if trovata:
                return {"data": trovata}
            raise ErroreHttp(422, messaggio + ". Controllarla sul sito di Aruba")
        if codice in self.DA_CORREGGERE:
            raise ErroreHttp(422, messaggio)
        if codice == "0012":
            raise ErroreHttp(401, messaggio)
        if codice in ("0093", "0097"):   # delega non valida, spazio esaurito
            raise ErroreHttp(403, messaggio)
        if codice == "0095":             # non l'ha nemmeno guardata
            raise ErroreHttp(503, messaggio)
        raise ErroreHttp(None, messaggio)

    def fattura(self, nome_file):
        return {"data": self._risposta(self._ricerca("out", "getByFilename", filename=nome_file, includeFile="false"))}

    def cerca(self, partita_iva, numero, data):
        """La fattura con quel numero e quella data, se Aruba l'ha presa in carico. Quelle scartate non
        contano: dopo la correzione si reinvia con lo stesso numero."""
        giorno = dt.date.fromisoformat(data)
        trovate = []
        for f in self._elenco("out", (giorno - dt.timedelta(days=1)).isoformat()):
            for d in f.get("invoices") or []:
                try:   # data e ora in UTC: può sembrare il giorno prima
                    vicina = abs((dt.date.fromisoformat(str(d.get("invoiceDate"))[:10]) - giorno).days) <= 1
                except ValueError:
                    vicina = False
                if vicina and d.get("number") == numero:
                    trovate.append((str(f.get("creationDate") or ""), self._risposta(f)))
        valide = [r for _, r in sorted(trovate, key=lambda t: t[0]) if r["state"] != "ERROR"]
        return valide[-1] if valide else None

    # Ciclo passivo -----------------------------------------------------------------
    def ricevute(self, dal):
        """(nome del file, id SDI) delle fatture dei fornitori arrivate da quel giorno."""
        return [(f["filename"], f.get("idSdi")) for f in self._elenco("in", dal) if f.get("filename")]

    def xml_ricevuta(self, nome_file):
        r = self._ricerca("in", "getInvoiceWithUnsignedFile", filename=nome_file)
        contenuto = r.get("unsignedFile") or r.get("file")
        if not contenuto:
            raise ValueError("Aruba non ha restituito il file")
        return estrai_xml(contenuto.encode("ascii"))

    def in_pausa(self):
        return self.orologio() < self._pausa_fino

    def motivo_rifiuto(self, e):
        if e.status == 403 and not e.corpo.get("errorCode") and not e.messaggio.startswith("Aruba "):
            return ("Aruba non permette l'uso dei web service con questo account: serve un account Premium, "
                    "o la delega a un Premium")
        return e.messaggio


class Connettore:
    def __init__(self, supabase, openapi, partita_iva, giorni_passive=30, lotto=5, minuti_sospese=15,
                 url_ambiente=None, url_aruba=None):
        self.db = supabase
        self.oa = openapi
        self.partita_iva = partita_iva
        self.giorni_passive = giorni_passive
        self.lotto = lotto
        self.minuti_sospese = minuti_sospese
        # Token e partita IVA di riserva (variabili d'ambiente), usati se la gestione non ne ha salvati
        self.riserva = (openapi, partita_iva)
        self.url_ambiente = url_ambiente or URL_AMBIENTE
        self.fonte = "server" if openapi else "nessuna"
        self.url_aruba = url_aruba or URL_ARUBA
        self.rifiuto = None          # perché l'accesso o la configurazione sono stati rifiutati
        self.passive_viste = set()   # file di Aruba già guardati (anche scartati)
        self.passive_fallite = {}    # file di Aruba non letti: quante volte
        self._passive_alle = None
        self._giro = 0
        self._ultima_configurazione = None

    # Configurazione ----------------------------------------------------------------
    def prepara(self):
        """Sceglie token e indirizzo per questo ciclo: prima quelli salvati dalla gestione,
        poi quelli del server. False se non ce n'è nessuno."""
        try:
            conf = self.db.rpc("sdi_configurazione")
        except ErroreHttp as e:
            if e.status != 404:   # database senza la funzione (non aggiornato): si usa la riserva
                raise
            conf = None
        fornitore = (conf or {}).get("fornitore") or "openapi"
        if fornitore == "aruba_manuale":
            self.oa, self.fonte = None, "gestione"
        elif fornitore == "aruba":
            if not isinstance(self.oa, Aruba) or self.oa.versione != conf.get("aggiornata_at"):
                self.oa = Aruba(conf["utente"], conf["password"], conf.get("partita_iva"), conf["ambiente"],
                                conf.get("aggiornata_at"), self.url_aruba[conf["ambiente"]])
                self.passive_viste, self.passive_fallite, self._passive_alle = set(), {}, None
            self.oa.partita_iva = self.partita_iva = conf.get("partita_iva")
            self.fonte = "gestione"
        elif conf and conf.get("token"):
            url = self.url_ambiente.get(conf.get("ambiente"), conf.get("url"))
            if self.oa is None or isinstance(self.oa, Aruba) or self.fonte != "gestione" or self.oa.token != conf["token"] or self.oa.url != url:
                self.oa = Openapi(url, conf["token"])
            self.partita_iva = conf.get("partita_iva") or self.riserva[1]
            self.fonte = "gestione"
        else:
            self.oa, self.partita_iva = self.riserva
            self.fonte = "server" if self.oa else "nessuna"
        attuale = (self.fonte, self.oa.url if self.oa else "",
                   self.oa.versione if isinstance(self.oa, Aruba) else self.oa.token[-4:] if self.oa else "")
        if attuale != self._ultima_configurazione:
            if isinstance(self.oa, Aruba):
                log.info("Aruba: %s (collegata dalla gestione)", self.oa.url)
            elif self.oa:
                log.info("Openapi: %s (token ...%s, dalla %s)", attuale[1], attuale[2],
                         "gestione" if self.fonte == "gestione" else "configurazione del server")
            else:
                log.info("Fatture non collegate o caricate a mano su Aruba: il connettore resta in attesa")
            self._ultima_configurazione = attuale
        return self.oa is not None

    def aggiorna_consumi(self, oggi=None):
        """Credito residuo e contatori del mese, se la gestione ha salvato l'APIKey e servono
        (chiesti col tasto Aggiorna o più vecchi di 30 minuti). Un errore qui non ferma le fatture."""
        try:
            k = self.db.rpc("sdi_chiave_consumi")
        except ErroreHttp as e:
            if e.status != 404:   # database non aggiornato: niente consumi
                log.warning("Consumi Openapi: %s", e.messaggio)
            return
        if not k or not k.get("da_aggiornare"):
            return
        base = URL_OAUTH.get(k.get("ambiente"), URL_OAUTH["prova"])
        basic = base64.b64encode(f"{k['account']}:{k['api_key']}".encode()).decode()
        intestazioni = {"Authorization": f"Basic {basic}", "Accept": "application/json"}
        mese = (oggi or dt.date.today()).strftime("%Y-%m")
        try:
            credito = (richiesta("GET", f"{base}/credit", intestazioni) or {}).get("data", {}).get("credit")
            contatori = (richiesta("GET", f"{base}/counters/month/{mese}", intestazioni) or {}).get("data") or {}
        except ErroreHttp as e:
            errore = ("Openapi rifiuta email o APIKey: ricollegare l'account dalla gestione"
                      if e.status in (401, 403) else f"Consumi non letti: {e.messaggio}")
            log.warning(errore)
            self.db.rpc("sdi_registra_consumi", {"p_consumi": None, "p_errore": errore})
            return
        self.db.rpc("sdi_registra_consumi", {"p_consumi": {"credito": credito, "mese": mese, "contatori": contatori},
                                             "p_errore": ""})

    def esegui(self):
        """Un ciclo con la configurazione aggiornata, e il suo esito registrato per la gestione."""
        self.aggiorna_consumi()
        if not self.prepara():
            self.registra(True, "Fatture caricate a mano su Aruba" if self.fonte == "gestione"
                          else "In attesa: account non collegato")
            return
        self.rifiuto = None
        try:
            self.ciclo()
        except ErroreHttp as e:
            self.registra(False, f"Ciclo interrotto: {e.messaggio}")
            raise
        if self.rifiuto:
            self.registra(False, self.rifiuto)
        elif illeggibili := [n for n, volte in self.passive_fallite.items() if volte >= 3]:
            self.registra(False, f"Fatture dei fornitori non lette, guardarle sul sito di Aruba: {', '.join(illeggibili[:3])}")
        else:
            self.registra(True, "")

    def registra(self, esito, messaggio):
        try:
            self.db.rpc("sdi_registra_ciclo", {"p_esito": esito, "p_messaggio": messaggio,
                                               "p_url": self.oa.url if self.oa else "", "p_fonte": self.fonte})
        except ErroreHttp as e:
            if e.status != 404:   # database non aggiornato: niente stato per la gestione, il resto va
                log.warning("Esito del ciclo non registrato: %s", e.messaggio)

    def ciclo(self):
        """Un passaggio completo. Gli errori su una fattura non fermano le altre."""
        self.riprendi_sospese()
        self.invia_coda()
        self.aggiorna_inviate()
        if isinstance(self.oa, Aruba):
            self.scarica_ricevute()
        elif self.partita_iva:
            self.scarica_passive()

    def segna_rifiuto(self, e):
        """True se l'errore riguarda accesso o configurazione: inutile insistere con le altre fatture."""
        if e.status not in (CONFIGURAZIONE_RIFIUTATA if isinstance(self.oa, Openapi) else (401, 403)):
            return False
        self.rifiuto = self.oa.motivo_rifiuto(e)
        return True

    # 1 ---------------------------------------------------------------------------
    def riprendi_sospese(self):
        for f in self.db.rpc("sdi_invii_sospesi", {"p_minuti": self.minuti_sospese}) or []:
            try:
                trovata = self.oa.cerca(self.partita_iva, f["numero"], f["data"])
            except ErroreHttp as e:
                log.warning("Fattura %s sospesa, ricerca fallita: %s", f["numero"], e.messaggio)
                if isinstance(self.oa, Aruba):
                    self.segna_rifiuto(e)
                continue
            if trovata:
                esito = {"ok": True, "risposta": trovata}
            else:
                esito = {"ok": False, "messaggio": "Invio interrotto, non era arrivata: rimessa in coda"}
            stato = self.db.rpc("sdi_esito_invio", {"p_documento_id": f["documento_id"], "p": esito})
            log.info("Fattura %s sospesa: %s", f["numero"], stato)

    # 2 ---------------------------------------------------------------------------
    def invia_coda(self):
        while not self.rifiuto and not self.oa.in_pausa():
            prese = self.db.rpc("sdi_prendi_da_inviare", {"p_limite": self.lotto}) or []
            for i, f in enumerate(prese):
                if not self.invia_una(f):
                    # Token o configurazione rifiutati: inutile provare le altre. Quelle già
                    # prese tornano in coda subito, con lo stesso motivo.
                    for altra in prese[i + 1:]:
                        self.esito(altra, {"ok": False, "http_status": None,
                                           "messaggio": self.rifiuto or "Non inviata: il servizio è occupato, si riprova"})
                    log.error("Invii sospesi: %s", self.rifiuto or "troppe richieste")
                    return
            if len(prese) < self.lotto:
                return

    def invia_una(self, f):
        """Valida e invia una fattura. False se bisogna fermarsi (accesso rifiutato, troppe richieste)."""
        try:
            validazione = (self.oa.valida(f["xml"]) or {}).get("data") or {}
            if validazione.get("valid") is False:
                raise ErroreHttp(422, f"XML non valido: {validazione.get('message')}")
        except ErroreHttp as e:
            # Validazione fallita o Openapi irraggiungibile: niente è stato inviato.
            self.esito(f, {"ok": False, "http_status": e.status, "messaggio": e.messaggio})
            return not self.segna_rifiuto(e)

        try:
            risposta = self.oa.invia(f["xml"])
        except ErroreHttp as e:
            if e.status is None:
                # Rete caduta durante l'invio: potrebbe essere arrivata. Resta
                # "invio_in_corso" e al prossimo giro la cerchiamo prima di reinviarla.
                log.warning("Fattura %s: esito dell'invio sconosciuto (%s)", f["numero"], e.messaggio)
                return True
            self.esito(f, {"ok": False, "http_status": e.status, "messaggio": e.messaggio})
            return not self.segna_rifiuto(e) and not self.oa.in_pausa()
        self.esito(f, {"ok": True, "risposta": risposta})
        return True

    def esito(self, f, esito):
        stato = self.db.rpc("sdi_esito_invio", {"p_documento_id": f["documento_id"], "p": esito})
        if esito["ok"]:
            log.info("Fattura %s inviata: %s", f["numero"], stato)
        else:
            log.warning("Fattura %s non inviata (%s): %s", f["numero"], stato, esito["messaggio"])

    # 3 ---------------------------------------------------------------------------
    def aggiorna_inviate(self):
        attese = self.db.rpc("sdi_in_attesa") or []
        if isinstance(self.oa, Aruba) and len(attese) > 8:
            # Poche ricerche al minuto: otto a giro, a turno
            inizio = self._giro * 8 % len(attese)
            attese = (attese + attese)[inizio:inizio + 8]
            self._giro += 1
        for f in attese:
            if self.rifiuto:
                return
            try:
                risposta = self.oa.fattura(f["openapi_id"])
            except ErroreHttp as e:
                log.warning("Stato della fattura %s non disponibile: %s", f["openapi_id"], e.messaggio)
                if e.status in (401, 403):
                    self.segna_rifiuto(e)
                continue
            stato = self.db.rpc("sdi_registra_risposta", {"p": risposta})
            log.info("Fattura %s: %s", f["openapi_id"], stato)

    # 4 ---------------------------------------------------------------------------
    def scarica_passive(self):
        dal = (dt.date.today() - dt.timedelta(days=self.giorni_passive)).isoformat()
        salta, pagina = 0, 100
        while True:
            try:
                risposta = self.oa.elenco(**{"fiscal_id": self.partita_iva, "direction": "incoming",
                                             "issue_date[after]": dal, "skip": salta, "limit": pagina})
            except ErroreHttp as e:
                log.warning("Elenco fatture passive non disponibile: %s", e.messaggio)
                if e.status in (401, 403):
                    self.segna_rifiuto(e)
                return
            fatture = (risposta or {}).get("data") or []
            for f in fatture:
                self.db.rpc("sdi_registra_risposta", {"p": f})
            if len(fatture) < pagina:
                break
            salta += pagina
        self.scarica_xml_passive()

    def scarica_xml_passive(self):
        """XML delle fatture passive nuove: il database ne legge le righe per i carichi."""
        for f in self.db.rpc("sdi_passive_senza_xml", {"p_limite": 20}) or []:
            try:
                xml = estrai_xml(self.oa.xml_fattura(f["openapi_id"]))
            except (ErroreHttp, ValueError) as e:
                messaggio = e.messaggio if isinstance(e, ErroreHttp) else str(e)
                log.warning("XML della fattura passiva %s non scaricato: %s", f["openapi_id"], messaggio)
                self.db.rpc("sdi_registra_xml_passiva",
                            {"p_openapi_id": f["openapi_id"], "p_xml": None, "p_errore": messaggio})
                continue
            righe = self.db.rpc("sdi_registra_xml_passiva", {"p_openapi_id": f["openapi_id"], "p_xml": xml})
            if righe < 0:
                log.warning("Fattura passiva %s: XML non leggibile", f["openapi_id"])
            else:
                log.info("Fattura passiva %s: %s righe", f["openapi_id"], righe)


    def scarica_ricevute(self):
        """Fatture dei fornitori da Aruba, ogni dieci minuti: il file dice già tutto, lo legge il database."""
        adesso = time.monotonic()
        if self.rifiuto or (self._passive_alle is not None and adesso - self._passive_alle < 600):
            return
        dal = (dt.date.today() - dt.timedelta(days=self.giorni_passive)).isoformat()
        try:
            ricevute = {n: sdi for n, sdi in self.oa.ricevute(dal) if n not in self.passive_viste}
        except ErroreHttp as e:
            log.warning("Elenco delle fatture dei fornitori non disponibile: %s", e.messaggio)
            self.segna_rifiuto(e)
            return
        mancanti = self.db.rpc("sdi_passive_mancanti", {"p_nomi": list(ricevute)}) or []
        self.passive_viste.update(set(ricevute) - set(mancanti))
        mancanti = [n for n in mancanti if self.passive_fallite.get(n, 0) < 3]
        for nome in mancanti[:15]:
            try:
                xml = self.oa.xml_ricevuta(nome)
            except ValueError as e:
                self.passive_fallite[nome] = self.passive_fallite.get(nome, 0) + 1
                log.warning("Fattura del fornitore %s non leggibile: %s", nome, e)
                continue
            except ErroreHttp as e:
                log.warning("Fattura del fornitore %s non scaricata: %s", nome, e.messaggio)
                if self.segna_rifiuto(e):
                    return
                continue
            r = self.db.rpc("sdi_registra_passiva_file", {"p_nome_file": nome, "p_xml": xml, "p_sdi_id": ricevute[nome]})
            self.passive_viste.add(nome)
            self.passive_fallite.pop(nome, None)
            log.info("Fattura del fornitore %s: %s %s", nome, r["esito"], r.get("motivo") or "")
        if len(mancanti) <= 15:   # altrimenti si continua subito al prossimo giro
            self._passive_alle = adesso


def da_ambiente():
    mancanti = [v for v in ("SUPABASE_URL", "SUPABASE_SERVICE_KEY") if not os.environ.get(v)]
    if mancanti:
        sys.exit(f"Variabili d'ambiente mancanti: {', '.join(mancanti)}")
    # OPENAPI_TOKEN facoltativo: di solito il token lo salva la gestione nel database
    token = os.environ.get("OPENAPI_TOKEN")
    return Connettore(
        Supabase(os.environ["SUPABASE_URL"], os.environ["SUPABASE_SERVICE_KEY"], os.environ.get("SUPABASE_ANON_KEY")),
        Openapi(os.environ.get("OPENAPI_URL", "https://test.invoice.openapi.com"), token) if token else None,
        partita_iva=os.environ.get("OPENAPI_FISCAL_ID"),
        giorni_passive=int(os.environ.get("PASSIVE_GIORNI", "30")),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--continuo", action="store_true", help="ripete il ciclo senza fermarsi")
    parser.add_argument("--intervallo", type=int, default=120, help="secondi tra un ciclo e l'altro (default 120)")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")

    connettore = da_ambiente()
    while True:
        try:
            connettore.esegui()
        except ErroreHttp as e:
            # Di solito Supabase non raggiungibile: si riprova al prossimo ciclo.
            log.error("Ciclo interrotto: %s", e.messaggio)
            if not args.continuo:
                sys.exit(1)
        if not args.continuo:
            return
        time.sleep(args.intervallo)


if __name__ == "__main__":
    main()
