"""Test d'integrazione del connettore SDI.

Il connettore parla con le vere funzioni sdi_* del database di prova (lanciato da
supabase/tests/esegui_test.ps1, che imposta PGHOST/PGPORT/PGUSER) attraverso un
piccolo sostituto di PostgREST, e con un finto Openapi che simula i casi difficili:
XML rifiutato, rete che cade durante l'invio, esito SDI che arriva dopo, fatture passive.

    python -I infra/connettore-sdi/test_connettore_sdi.py   (con il database di prova attivo)
"""

import base64
import http.server
import json
import logging
import os
import re
import subprocess
import sys
import threading
import unittest
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import connettore_sdi as cs  # noqa: E402

DB = os.environ.get("MDR_TEST_DB", "mdr_test")
CHIAVE = "chiave-servizio-di-prova"
TOKEN = "token-openapi-di-prova"
PIVA = "01234567890"


def psql(sql, ruolo=None):
    if ruolo:
        sql = f"set role {ruolo}; {sql}"
    # SQL da standard input in UTF-8: con -c, su Windows, psql riceverebbe il testo nella
    # codifica ANSI e le lettere accentate arriverebbero sbagliate.
    r = subprocess.run(["psql", "-X", "-A", "-t", "-q", "-v", "ON_ERROR_STOP=1", "-d", DB, "-f", "-"],
                       input=sql, capture_output=True, text=True, encoding="utf-8",
                       env={**os.environ, "PGCLIENTENCODING": "UTF8", "PGOPTIONS": "-c client_min_messages=warning"})
    if r.returncode != 0:
        raise RuntimeError(r.stderr.strip())
    return r.stdout.strip()


def letterale(v):
    if v is None:
        return "null"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, (dict, list)):
        return "'" + json.dumps(v).replace("'", "''") + "'::jsonb"
    return "'" + str(v).replace("'", "''") + "'"


# --- Sostituto di PostgREST per le sole RPC --------------------------------------
class FintoPostgrest(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_POST(self):
        m = re.fullmatch(r"/rest/v1/rpc/(\w+)", self.path)
        if not m or self.headers.get("apikey") != CHIAVE or self.headers.get("Authorization") != f"Bearer {CHIAVE}":
            return self.rispondi(401, {"message": "chiave non valida"})
        nome = m.group(1)
        parametri = json.loads(self.rfile.read(int(self.headers["Content-Length"])) or b"{}")
        argomenti = ", ".join(f"{k} => {letterale(v)}" for k, v in parametri.items())
        insieme = psql(f"select proretset from pg_proc where proname = '{nome}'") == "t"
        if insieme:
            sql = f"select coalesce(jsonb_agg(to_jsonb(t)), '[]'::jsonb) from public.{nome}({argomenti}) t"
        else:
            sql = f"select to_jsonb(public.{nome}({argomenti}))"
        try:
            risultato = psql(sql, ruolo="service_role")
        except RuntimeError as e:
            return self.rispondi(400, {"message": str(e)})
        self.rispondi(200, json.loads(risultato or "null"))

    def rispondi(self, codice, corpo):
        dati = json.dumps(corpo).encode()
        self.send_response(codice)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(dati)))
        self.end_headers()
        self.wfile.write(dati)


# --- Finto Openapi ----------------------------------------------------------------
class StatoOpenapi:
    def __init__(self):
        self.fatture = {}       # id -> InvoiceResponse
        self.letture = {}       # id -> quante GET
        self.inviate = []       # numeri inviati, in ordine
        self.passive = [{"id": "oa-passiva-1", "state": "RECEIVED", "direction": "incoming", "type": "TD01",
                         "document_number": "A/77", "issue_date": "2026-10-01",
                         "total_amount_excluding_tax": 100, "total_tax_amount": 22,
                         "total_amount_including_tax": 122, "sender": {"name": "Fornitore Connettore", "vat_id": "IT11111111111"},
                         "details": {"sdi_id": "999"}}]
        self.richieste_passive = []


XML_PASSIVA = (
    '<?xml version="1.0" encoding="windows-1252"?>'
    '<ns2:FatturaElettronica xmlns:ns2="http://ivaservizi.agenziaentrate.gov.it/docs/xsd/fatture/v1.2" versione="FPR12">'
    '<FatturaElettronicaHeader/><FatturaElettronicaBody><DatiBeniServizi>'
    '<DettaglioLinee><NumeroLinea>1</NumeroLinea><CodiceArticolo><CodiceTipo>EAN</CodiceTipo>'
    '<CodiceValore>8001234567895</CodiceValore></CodiceArticolo><Descrizione>Caffè macinato</Descrizione>'
    '<Quantita>10.00</Quantita><PrezzoUnitario>10.00</PrezzoUnitario><PrezzoTotale>100.00</PrezzoTotale>'
    '<AliquotaIVA>22.00</AliquotaIVA></DettaglioLinee>'
    '</DatiBeniServizi></FatturaElettronicaBody></ns2:FatturaElettronica>')


def numero_da_xml(xml):
    return re.search(r"<Numero>([^<]+)</Numero>", xml).group(1)


def finto_openapi(stato):
    class Gestore(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def autorizzato(self):
            if self.headers.get("Authorization") != f"Bearer {TOKEN}":
                self.rispondi(401, {"success": False, "message": "Unauthorized", "error": 401})
                return False
            return True

        def do_POST(self):
            if not self.autorizzato():
                return
            xml = self.rfile.read(int(self.headers["Content-Length"])).decode("utf-8")
            assert self.headers.get("Content-Type") == "application/xml"
            if self.path == "/IT-invoices_validate":
                if "XML-ROTTO" in xml:
                    return self.rispondi(422, {"data": None, "success": False,
                                               "message": "XML Validation Failed: Causale", "error": 422})
                return self.rispondi(200, {"data": {"valid": True, "message": "XML structure is valid."}})
            if self.path == "/IT-invoices":
                numero = numero_da_xml(xml)
                oid = f"oa-{len(stato.fatture) + 1}"
                fattura = {"id": oid, "state": "NEW", "direction": "outgoing", "document_number": numero,
                           "issue_date": re.search(r"<Data>([^<]+)</Data>", xml).group(1),
                           "details": {"sdi_status": "BOOKED"}}
                stato.fatture[oid] = fattura
                stato.inviate.append(numero)
                if "RETE-CADUTA" in xml and stato.inviate.count(numero) == 1:
                    # Openapi la riceve ma la connessione cade prima della risposta
                    self.close_connection = True
                    self.connection.shutdown(2)
                    return
                return self.rispondi(200, {"data": fattura})
            self.rispondi(404, {"message": "not found"})

        def do_GET(self):
            if not self.autorizzato():
                return
            url = urllib.parse.urlparse(self.path)
            q = dict(urllib.parse.parse_qsl(url.query))
            m = re.fullmatch(r"/IT-invoices/([\w-]+)", url.path)
            if m and self.headers.get("Content-Type") == "application/xml":
                # XML originale della fattura passiva, come lo manda il fornitore (windows-1252)
                dati = XML_PASSIVA.encode("cp1252")
                self.send_response(200)
                self.send_header("Content-Type", "application/xml")
                self.send_header("Content-Length", str(len(dati)))
                self.end_headers()
                self.wfile.write(dati)
                return
            if m:
                oid = m.group(1)
                stato.letture[oid] = stato.letture.get(oid, 0) + 1
                f = dict(stato.fatture[oid])
                # Prima lettura: ancora in viaggio. Dalla seconda: consegnata.
                if stato.letture[oid] >= 2:
                    f.update(state="DONE", details={"sdi_status": "DELIVERED", "sdi_id": f"sdi-{oid}",
                                                     "sdi_message": "Ricevuta di consegna"})
                return self.rispondi(200, {"data": f})
            if url.path == "/IT-invoices":
                if q.get("direction") == "incoming":
                    stato.richieste_passive.append(q)
                    salta, limite = int(q.get("skip", 0)), int(q.get("limit", 100))
                    return self.rispondi(200, {"data": stato.passive[salta:salta + limite], "success": True})
                trovate = [f for f in stato.fatture.values()
                           if f["document_number"] == q.get("document_number") and f["issue_date"] == q.get("issue_date")]
                return self.rispondi(200, {"data": trovate, "success": True})
            self.rispondi(404, {"message": "not found"})

        def rispondi(self, codice, corpo):
            dati = json.dumps(corpo).encode()
            self.send_response(codice)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(dati)))
            self.end_headers()
            self.wfile.write(dati)

    return Gestore


def avvia(gestore):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), gestore)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, f"http://127.0.0.1:{server.server_address[1]}"


def stato_fattura(doc):
    return psql(f"select stato from fatture_sdi where documento_id = '{doc}'")


def dati_di_base():
    psql("""
        insert into auth.users (id) values ('00000000-0000-0000-0006-0000000000a1') on conflict do nothing;
        insert into operatori (id, nome, ruolo) values ('00000000-0000-0000-0006-0000000000a1', 'Resp C', 'responsabile')
            on conflict do nothing;
        insert into clienti (id, ragione_sociale, partita_iva, indirizzo, cap, comune, codice_destinatario)
        values ('00000000-0000-0000-0006-0000000000e1', 'Cliente Connettore Srl', '09876543210',
                'Via Prova, 1', '00100', 'Roma', 'ABC1234') on conflict do nothing;
        update impostazioni set ragione_sociale = coalesce(nullif(ragione_sociale, ''), 'Negozio'),
               partita_iva = coalesce(partita_iva, '01234567890'), indirizzo = coalesce(indirizzo, 'Via 1'),
               cap = coalesce(cap, '00100'), comune = coalesce(comune, 'Roma');
    """)


class TestConnettore(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Le fatture lasciate dagli altri test non devono entrare in questo scenario.
        psql("update fatture_sdi set stato = 'consegnata'")
        dati_di_base()
        cls.doc = {}
        for nome, causale in (("buona", "Fattura normale"), ("rotta", "XML-ROTTO"), ("rete", "RETE-CADUTA")):
            richiesta = {"cliente_id": "00000000-0000-0000-0006-0000000000e1", "causale": causale,
                         "righe": [{"descrizione": f"Articolo {nome}", "quantita": 1000,
                                    "prezzo_unitario": 1220, "aliquota_bp": 2200}]}
            cls.doc[nome] = psql("select test.come('00000000-0000-0000-0006-0000000000a1'); "
                                 f"select emetti_fattura({letterale(richiesta)})", ruolo="authenticated").splitlines()[-1]

        cls.pgrst, url_db = avvia(FintoPostgrest)
        cls.stato_oa = StatoOpenapi()
        cls.oa, url_oa = avvia(finto_openapi(cls.stato_oa))
        cls.connettore = cs.Connettore(cs.Supabase(url_db, CHIAVE), cs.Openapi(url_oa, TOKEN), PIVA,
                                       minuti_sospese=0)

    @classmethod
    def tearDownClass(cls):
        cls.pgrst.shutdown()
        cls.oa.shutdown()

    def test_flusso_completo(self):
        c, oa, doc = self.connettore, self.stato_oa, self.doc

        # Primo ciclo: la buona parte, la rotta è rifiutata in validazione (mai inviata),
        # per la terza la rete cade dopo che Openapi l'ha ricevuta.
        c.ciclo()
        self.assertEqual(stato_fattura(doc["buona"]), "inviata")
        self.assertEqual(stato_fattura(doc["rotta"]), "errore")
        self.assertIn("XML Validation Failed",
                      psql(f"select ultimo_errore from fatture_sdi where documento_id = '{doc['rotta']}'"))
        self.assertEqual(stato_fattura(doc["rete"]), "invio_in_corso")
        self.assertEqual(len(oa.inviate), 2, "la fattura rotta non deve arrivare a Openapi")
        # Passive scaricate dagli ultimi 30 giorni, solo con la nostra partita IVA
        self.assertEqual(oa.richieste_passive[0]["fiscal_id"], PIVA)
        self.assertIn("issue_date[after]", oa.richieste_passive[0])
        self.assertEqual(psql("select totale from fatture_passive where openapi_id = 'oa-passiva-1'"), "12200")
        # XML scaricato e righe lette, con la lettera accentata decodificata da windows-1252
        self.assertEqual(psql("select r.descrizione || ' ' || r.quantita || ' ' || r.prezzo_totale "
                              "from fatture_passive_righe r join fatture_passive f on f.id = r.fattura_passiva_id "
                              "where f.openapi_id = 'oa-passiva-1'"), "Caffè macinato 10000 10000")

        # Secondo ciclo: la fattura "rete" viene ritrovata su Openapi, non reinviata;
        # la buona riceve l'esito definitivo.
        c.ciclo()
        self.assertEqual(len(oa.inviate), 2, "doppio invio dopo la caduta di rete")
        self.assertIn(stato_fattura(doc["rete"]), ("inviata", "consegnata"))
        self.assertEqual(stato_fattura(doc["buona"]), "consegnata")
        self.assertEqual(psql(f"select sdi_stato from fatture_sdi where documento_id = '{doc['buona']}'"), "DELIVERED")

        # Terzo ciclo: tutto definitivo, nessuna nuova richiesta di invio
        c.ciclo()
        self.assertEqual(stato_fattura(doc["rete"]), "consegnata")
        self.assertEqual(len(oa.inviate), 2)
        # Passive: riscaricate a ogni ciclo ma salvate una volta sola
        self.assertEqual(psql("select count(*) from fatture_passive where openapi_id = 'oa-passiva-1'"), "1")

    def test_credenziali_rifiutate(self):
        # Token scaduto: nessuna fattura finisce in errore, nessuna parte, tutte restano in coda.
        sbagliato = cs.Connettore(self.connettore.db, cs.Openapi(self.connettore.oa.url, "scaduto"), PIVA)
        with self.assertLogs("connettore_sdi", level="ERROR") as registro:
            sbagliato.invia_coda()
        self.assertIn("Openapi rifiuta il token", " ".join(registro.output))
        documenti = ", ".join(f"'{d}'" for d in self.doc.values())
        self.assertEqual(psql(f"select string_agg(distinct stato, ',') from fatture_sdi where documento_id in ({documenti})"),
                         "da_inviare")
        self.assertEqual(self.stato_oa.inviate, [])
        # rimette le fatture come appena emesse per gli altri test
        psql(f"update fatture_sdi set prossimo_tentativo_at = null, tentativi = 0, ultimo_errore = null "
             f"where documento_id in ({documenti})")

    def test_estrai_xml(self):
        xml = XML_PASSIVA.encode("cp1252")
        self.assertEqual(cs.estrai_xml(xml), XML_PASSIVA)
        # busta .p7m: l'XML sta intero dentro byte binari della firma
        p7m = b"\x30\x82\x1a\x2b\x06\x09\x2a\x86\x48\x86\xf7\x0d\x01\x07\x02\xa0\x82" + xml + b"\xa0\x82\x05\x00\x30\x82"
        self.assertEqual(cs.estrai_xml(p7m), XML_PASSIVA)
        self.assertEqual(cs.estrai_xml(base64.b64encode(p7m)), XML_PASSIVA)
        with self.assertRaises(ValueError):
            cs.estrai_xml(b"<html>errore</html>")

    def test_token_sbagliato(self):
        oa = cs.Openapi(self.connettore.oa.url, "sbagliato")
        with self.assertRaises(cs.ErroreHttp) as e:
            oa.fattura("oa-1")
        self.assertEqual(e.exception.status, 401)

    def test_chiave_ingresso_separata(self):
        # Server nativo su Windows: Caddy vuole la chiave anon in apikey, la service_role va in Authorization
        ricevute = []

        class Ingresso(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_POST(self):
                ricevute.append((self.headers.get("apikey"), self.headers.get("Authorization")))
                self.rfile.read(int(self.headers.get("Content-Length") or 0))
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", "2")
                self.end_headers()
                self.wfile.write(b"[]")

        server, url = avvia(Ingresso)
        try:
            cs.Supabase(url, "chiave-servizio", "chiave-anon").rpc("sdi_invii_sospesi")
            cs.Supabase(url, "chiave-servizio").rpc("sdi_invii_sospesi")   # come su Supabase: la stessa
        finally:
            server.shutdown()
            server.server_close()
        self.assertEqual(ricevute, [("chiave-anon", "Bearer chiave-servizio"),
                                    ("chiave-servizio", "Bearer chiave-servizio")])

    def test_configurazione_dalla_gestione(self):
        # Il token salvato dalla gestione vale più di quello del server; l'ambiente sceglie l'indirizzo.
        url_oa = self.connettore.oa.url
        c = cs.Connettore(self.connettore.db, cs.Openapi(url_oa, "token-del-server"), "99999999999",
                          url_ambiente={"prova": url_oa, "produzione": "http://127.0.0.1:9"})
        documenti = ", ".join(f"'{d}'" for d in self.doc.values())
        # Le fatture degli altri test restano ferme: qui conta solo quale token si usa
        psql(f"update fatture_sdi set prossimo_tentativo_at = now() + interval '1 day' where documento_id in ({documenti})")
        try:
            # Nessun token in gestione: si usa quello del server (qui sbagliato) e l'esito lo dice
            psql("delete from configurazione_sdi; delete from connettore_sdi")
            c.esegui()
            self.assertEqual(c.fonte, "server")
            self.assertEqual(psql("select esito || ' ' || fonte from connettore_sdi"), "false server")
            self.assertIn("rifiuta il token", psql("select messaggio from connettore_sdi"))

            # Token salvato dalla gestione, in prova: giusto, il ciclo va e lo registra
            psql(f"insert into configurazione_sdi (token, ambiente) values ('{TOKEN}', 'prova')")
            c.esegui()
            self.assertEqual((c.fonte, c.oa.url, c.oa.token), ("gestione", url_oa, TOKEN))
            self.assertEqual(c.partita_iva, psql("select partita_iva from impostazioni"))
            self.assertEqual(psql("select esito || ' ' || fonte || ' ' || url from connettore_sdi"),
                             f"true gestione {url_oa}")

            # Passato in produzione (qui irraggiungibile): cambia indirizzo al ciclo dopo, senza riavvio
            psql("update configurazione_sdi set ambiente = 'produzione'")
            c.esegui()
            self.assertEqual(c.oa.url, "http://127.0.0.1:9")

            # Scollegato dalla gestione e niente token sul server: in attesa, senza errori
            psql("delete from configurazione_sdi")
            vuoto = cs.Connettore(self.connettore.db, None, None)
            vuoto.esegui()
            self.assertIsNone(vuoto.oa)
            self.assertEqual(psql("select esito || ' ' || fonte || ' ' || messaggio from connettore_sdi"),
                             "true nessuna In attesa: account non collegato")
        finally:
            psql("delete from configurazione_sdi; delete from connettore_sdi")
            psql(f"update fatture_sdi set prossimo_tentativo_at = null, tentativi = 0, ultimo_errore = null "
                 f"where documento_id in ({documenti})")

    def test_supabase_irraggiungibile(self):
        db = cs.Supabase("http://127.0.0.1:9", CHIAVE)
        with self.assertRaises(cs.ErroreHttp) as e:
            db.rpc("sdi_in_attesa")
        self.assertIsNone(e.exception.status)


# --- Finto Aruba --------------------------------------------------------------------
class StatoAruba:
    def __init__(self):
        self.accessi = []        # corpi delle richieste di accesso
        self.fatture = {}        # nome del file -> fattura inviata
        self.caricati = []       # XML ricevuti con l'upload
        self.ricevute = {}       # nome del file -> contenuto (base64) delle fatture dei fornitori
        self.scaricate = []
        self.troppe = False      # 429 sull'upload
        self.vietato = False     # 403: account senza web service
        self.indirizzi = []


def xml_fornitore(numero, cliente=PIVA, fornitore="22222222222"):
    return ('<?xml version="1.0" encoding="UTF-8"?><p:FatturaElettronica xmlns:p="http://ivaservizi.agenziaentrate.gov.it/docs/xsd/'
            'fatture/v1.2" versione="FPR12"><FatturaElettronicaHeader><CedentePrestatore><DatiAnagrafici><IdFiscaleIVA>'
            f'<IdPaese>IT</IdPaese><IdCodice>{fornitore}</IdCodice></IdFiscaleIVA><Anagrafica><Denominazione>Fornitore Aruba'
            '</Denominazione></Anagrafica></DatiAnagrafici></CedentePrestatore><CessionarioCommittente><DatiAnagrafici><IdFiscaleIVA>'
            f'<IdPaese>IT</IdPaese><IdCodice>{cliente}</IdCodice></IdFiscaleIVA></DatiAnagrafici></CessionarioCommittente>'
            '</FatturaElettronicaHeader><FatturaElettronicaBody><DatiGenerali><DatiGeneraliDocumento><TipoDocumento>TD01'
            f'</TipoDocumento><Divisa>EUR</Divisa><Data>2026-12-01</Data><Numero>{numero}</Numero><ImportoTotaleDocumento>122.00'
            '</ImportoTotaleDocumento></DatiGeneraliDocumento></DatiGenerali><DatiBeniServizi><DettaglioLinee><NumeroLinea>1'
            '</NumeroLinea><Descrizione>Caffè</Descrizione><Quantita>10.00</Quantita><PrezzoUnitario>10.00</PrezzoUnitario>'
            '<PrezzoTotale>100.00</PrezzoTotale><AliquotaIVA>22.00</AliquotaIVA></DettaglioLinee><DatiRiepilogo><AliquotaIVA>22.00'
            '</AliquotaIVA><ImponibileImporto>100.00</ImponibileImporto><Imposta>22.00</Imposta></DatiRiepilogo></DatiBeniServizi>'
            '</FatturaElettronicaBody></p:FatturaElettronica>')


def finto_aruba(stato):
    class Gestore(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def autorizzato(self):
            stato.indirizzi.append(self.path)
            if self.headers.get("Authorization") != "Bearer accesso-aruba":
                self.rispondi(401, {"error": "Full authentication is required to access this resource"})
                return False
            if stato.vietato:
                self.rispondi(403, {"message": "Forbidden"})
                return False
            return True

        def do_POST(self):
            corpo = self.rfile.read(int(self.headers["Content-Length"])).decode("utf-8")
            if self.path == "/auth/signin":
                campi = dict(urllib.parse.parse_qsl(corpo))
                stato.accessi.append(campi)
                if campi.get("grant_type") == "refresh_token" or campi.get("password") == "pass & word+1":
                    return self.rispondi(200, {"access_token": "accesso-aruba", "token_type": "bearer", "expires_in": 1800,
                                               "refresh_token": "rinnovo"})
                return self.rispondi(400, {"error": "invalid_grant",
                                           "error_description": "The user name or password is incorrect."})
            if not self.autorizzato():
                return
            if stato.troppe:
                return self.rispondi(429, {"message": "Too Many Requests"})
            xml = base64.b64decode(json.loads(corpo)["dataFile"], validate=True).decode("utf-8")
            if "<IdTrasmittente><IdPaese>IT</IdPaese><IdCodice>01879020517</IdCodice></IdTrasmittente>" not in xml:
                return self.rispondi(200, {"errorCode": "0094", "errorDescription": "ID Trasmittente diverso", "uploadFileName": None})
            if "XML-ROTTO" in xml:
                return self.rispondi(200, {"errorCode": "0092", "errorDescription": "Errore in validazione XSD", "uploadFileName": None})
            stato.caricati.append(xml)
            nome = f"IT01879020517_a{len(stato.caricati):04d}.xml.p7m"
            data = re.search(r"<Data>([^<]+)</Data>", xml).group(1)
            stato.fatture[nome] = {"filename": nome, "invoiceType": "FPR12", "idSdi": "77", "errorCode": None,
                                   "creationDate": f"{data}T10:00:{len(stato.caricati):02d}.000+0000",
                                   "invoices": [{"number": numero_da_xml(xml), "invoiceDate": f"{data}T00:00:00.000Z",
                                                 "status": "Presa in carico", "statusDescription": ""}]}
            if "RETE-CADUTA" in xml and len([x for x in stato.caricati if x == xml]) == 1:
                self.close_connection = True
                self.connection.shutdown(2)
                return
            self.rispondi(200, {"errorCode": "0000", "errorDescription": "Operazione effettuata - abc", "uploadFileName": nome})

        def do_GET(self):
            if not self.autorizzato():
                return
            url = urllib.parse.urlparse(self.path)
            q = dict(urllib.parse.parse_qsl(url.query))
            if url.path.endswith("/findByUsername"):
                assert q["username"] == "utente.aruba"
                uscita = "/out/" in url.path
                assert q["vatcodeSender" if uscita else "vatcodeReceiver"] == PIVA
                tutte = list(stato.fatture.values()) if uscita else [
                    {"filename": n, "idSdi": "88", "invoices": [{}]} for n in stato.ricevute]
                # Due per pagina, per provare lo scorrimento
                pagina = int(q["page"])
                fette = max(1, (len(tutte) + 1) // 2)
                return self.rispondi(200, {"errorCode": "0000", "content": tutte[(pagina - 1) * 2:pagina * 2],
                                           "last": pagina >= fette, "totalPages": fette})
            if url.path == "/services/invoice/out/getByFilename":
                return self.rispondi(200, stato.fatture[q["filename"]])
            if url.path == "/services/invoice/in/getInvoiceWithUnsignedFile":
                stato.scaricate.append(q["filename"])
                return self.rispondi(200, {"errorCode": None, "unsignedFile": stato.ricevute[q["filename"]], "signed": True})
            self.rispondi(404, {"message": "not found"})

        def rispondi(self, codice, corpo):
            dati = json.dumps(corpo).encode()
            self.send_response(codice)
            self.send_header("Content-Type", "application/json;charset=UTF-8")
            self.send_header("Content-Length", str(len(dati)))
            self.end_headers()
            self.wfile.write(dati)

    return Gestore


class TestAruba(unittest.TestCase):
    """Le stesse funzioni del database, con Aruba al posto di Openapi."""

    @classmethod
    def setUpClass(cls):
        dati_di_base()

    def setUp(self):
        psql("update fatture_sdi set stato = 'consegnata' where stato <> 'consegnata'; delete from connettore_sdi; "
             "update fatture_sdi set openapi_id = null where openapi_id like 'IT01879020517%'; "
             "delete from configurazione_sdi; delete from fatture_passive where fornitore_nome = 'Fornitore Aruba'")
        self.piva_prima = psql("select partita_iva from impostazioni")
        psql(f"update impostazioni set partita_iva = '{PIVA}'")
        self.pgrst, url_db = avvia(FintoPostgrest)
        self.stato = StatoAruba()
        self.aruba, self.url = avvia(finto_aruba(self.stato))
        self.c = cs.Connettore(cs.Supabase(url_db, CHIAVE), None, None, minuti_sospese=0,
                               url_aruba={"prova": (self.url, self.url), "produzione": ("http://127.0.0.1:9", "http://127.0.0.1:9")})

    def tearDown(self):
        psql(f"delete from configurazione_sdi; delete from connettore_sdi; update impostazioni set partita_iva = '{self.piva_prima}'; "
             "update fatture_sdi set stato = 'consegnata' where stato <> 'consegnata'")
        for s in (self.pgrst, self.aruba):
            s.shutdown()
            s.server_close()

    def configura(self, password="pass & word+1"):
        psql("insert into configurazione_sdi (fornitore, utente, password, ambiente) values "
             f"('aruba', 'utente.aruba', '{password}', 'prova') on conflict (id) do update "
             "set password = excluded.password, aggiornata_at = clock_timestamp()")

    def emetti(self, causale):
        richiesta = {"cliente_id": "00000000-0000-0000-0006-0000000000e1", "causale": causale,
                     "righe": [{"descrizione": "Articolo", "quantita": 1000, "prezzo_unitario": 1220, "aliquota_bp": 2200}]}
        return psql("select test.come('00000000-0000-0000-0006-0000000000a1'); "
                    f"select emetti_fattura({letterale(richiesta)})", ruolo="authenticated").splitlines()[-1]

    def campo(self, doc, nome):
        return psql(f"select {nome} from fatture_sdi where documento_id = '{doc}'")

    def segna(self, doc, stato, descrizione=""):
        self.stato.fatture[self.campo(doc, "openapi_id")]["invoices"][0].update(status=stato, statusDescription=descrizione)

    def ciclo_registrato(self):
        return psql("select esito || ' ' || messaggio from connettore_sdi")

    def test_invio_ed_esiti(self):
        prima = self.emetti("Emessa quando c'era Openapi")   # già in coda col trasmittente del negozio
        self.assertIn(f"<IdTrasmittente><IdPaese>IT</IdPaese><IdCodice>{PIVA}</IdCodice>", self.campo(prima, "xml"))
        self.configura()
        rotta, rete = self.emetti("XML-ROTTO"), self.emetti("RETE-CADUTA")
        self.c.esegui()
        self.assertEqual(self.ciclo_registrato().strip(), "true")
        self.assertEqual(self.stato.accessi, [{"grant_type": "password", "username": "utente.aruba", "password": "pass & word+1"}])
        self.assertFalse([i for i in self.stato.indirizzi if "word" in i], "password nell'indirizzo")
        self.assertEqual(self.campo(prima, "stato"), "inviata")
        self.assertEqual(self.campo(prima, "openapi_id"), "IT01879020517_a0001.xml.p7m")
        self.assertIn("<IdCodice>01879020517</IdCodice></IdTrasmittente>", self.campo(prima, "xml"))
        self.assertEqual(self.campo(rotta, "stato || ' ' || ultimo_errore"), "errore Aruba 0092: Errore in validazione XSD")
        self.assertEqual(self.campo(rete, "stato"), "invio_in_corso")

        # Ritrovata per numero e data, non reinviata; l'altra è consegnata
        self.segna(prima, "Consegnata")
        self.c.esegui()
        self.assertEqual(len(self.stato.caricati), 2, "doppio invio")
        self.assertEqual(self.campo(rete, "stato || ' ' || openapi_id"), "inviata IT01879020517_a0002.xml.p7m")
        self.assertEqual(self.campo(prima, "stato || ' ' || sdi_stato || ' ' || sdi_id"), "consegnata RC 77")
        self.assertEqual(len(self.stato.accessi), 1, "il token si riusa")

        # Scartata: corretta e rigenerata riparte con lo stesso numero, e quella scartata non inganna la ricerca
        self.segna(rete, "Scartata", "00305 partita IVA non valida")
        self.c.esegui()
        self.assertEqual(self.campo(rete, "stato || ' ' || sdi_stato || ' ' || ultimo_errore"),
                         "scartata NS 00305 partita IVA non valida")
        d = psql(f"select d.numero || ' ' || d.data from documenti d where id = '{rete}'").split()
        self.assertIsNone(self.c.oa.cerca(PIVA, d[0], d[1]))
        psql("select test.come('00000000-0000-0000-0006-0000000000a1'); "
             f"select rigenera_fattura_sdi('{rete}')", ruolo="authenticated")
        self.c.esegui()
        self.assertEqual(self.campo(rete, "stato || ' ' || openapi_id"), "inviata IT01879020517_a0003.xml.p7m")
        self.segna(rete, "Non consegnata")
        self.c.esegui()
        self.assertEqual(self.campo(rete, "stato || ' ' || sdi_stato"), "consegnata MC")
        self.assertIn("cassetto fiscale", self.campo(rete, "sdi_messaggio"))

    def test_password_sbagliata(self):
        self.configura("sbagliata")
        doc = self.emetti("Resta in coda")
        with self.assertLogs("connettore_sdi", level="ERROR"):
            self.c.esegui()
        self.assertIn("false Aruba rifiuta nome utente o password", self.ciclo_registrato())
        self.assertEqual(self.campo(doc, "stato"), "da_inviare")
        # Non si insiste: Aruba potrebbe bloccare l'utenza
        psql("update fatture_sdi set prossimo_tentativo_at = null")
        with self.assertLogs("connettore_sdi", level="ERROR"):
            self.c.esegui()
        self.assertEqual(len(self.stato.accessi), 1)
        # Ricollegata con quella giusta parte senza riavviare
        self.configura()
        psql("update fatture_sdi set prossimo_tentativo_at = null")
        self.c.esegui()
        self.assertEqual(self.campo(doc, "stato"), "inviata")

    def test_account_senza_web_service(self):
        self.configura()
        doc = self.emetti("Account base")
        self.stato.vietato = True
        with self.assertLogs("connettore_sdi", level="ERROR"):
            self.c.esegui()
        self.assertIn("serve un account Premium", self.ciclo_registrato())
        self.assertEqual(self.campo(doc, "stato"), "da_inviare")

    def test_troppe_richieste(self):
        self.configura()
        docs = [self.emetti("Una"), self.emetti("Due")]
        self.stato.troppe = True
        with self.assertLogs("connettore_sdi", level="ERROR"):
            self.c.esegui()
        tentativi = len([i for i in self.stato.indirizzi if i.endswith("/upload")])
        self.assertEqual(tentativi, 1, "dopo un 429 ci si ferma")
        self.stato.troppe = False
        psql("update fatture_sdi set prossimo_tentativo_at = null")
        self.c.esegui()
        self.assertEqual([self.campo(d, "stato") for d in docs], ["da_inviare", "da_inviare"])
        self.c.oa._pausa_fino = 0
        self.c.esegui()
        self.assertEqual([self.campo(d, "stato") for d in docs], ["inviata", "inviata"])

    def test_fatture_dei_fornitori(self):
        self.configura()
        b64 = lambda t: base64.b64encode(t.encode("utf-8")).decode()  # noqa: E731
        self.stato.ricevute = {"IT111_a.xml.p7m": b64(b64(xml_fornitore("A/1"))),   # base64 due volte, come nell'esempio di Aruba
                               "IT111_b.xml": b64(xml_fornitore("A/2")),
                               "IT111_c.xml": b64(xml_fornitore("A/1")),            # la stessa fattura, altro file
                               "IT111_d.xml": b64(xml_fornitore("A/3", cliente="33333333333")),
                               "IT111_e.xml": b64("<html>niente</html>")}
        for _ in range(4):
            self.c._passive_alle = None
            self.c.esegui()
        righe = psql("select numero || ' ' || totale || ' ' || fornitore_partita_iva || ' ' || r.descrizione from fatture_passive f "
                     "join fatture_passive_righe r on r.fattura_passiva_id = f.id where fornitore_nome = 'Fornitore Aruba' order by 1")
        self.assertEqual(righe.splitlines(), ["A/1 12200 IT22222222222 Caffè", "A/2 12200 IT22222222222 Caffè"])
        self.assertEqual({n: self.stato.scaricate.count(n) for n in self.stato.ricevute},
                         {"IT111_a.xml.p7m": 1, "IT111_b.xml": 1, "IT111_c.xml": 1, "IT111_d.xml": 1, "IT111_e.xml": 3})
        self.assertIn("IT111_e.xml", self.ciclo_registrato())

    def test_a_mano(self):
        psql("insert into configurazione_sdi (fornitore, ambiente) values ('aruba_manuale', 'produzione')")
        doc = self.emetti("A mano")
        # Nemmeno il token di riserva del server deve spedirla
        riserva = cs.Connettore(self.c.db, cs.Openapi("http://127.0.0.1:9", TOKEN), PIVA)
        riserva.esegui()
        self.assertEqual(self.campo(doc, "stato"), "da_inviare")
        self.assertEqual(self.ciclo_registrato(), "true Fatture caricate a mano su Aruba")

    def test_accesso_e_limiti(self):
        ora = [1000.0]
        dormite = []

        def dormi(s):
            dormite.append(s)
            ora[0] += s
        a = cs.Aruba("utente.aruba", "pass & word+1", PIVA, url=(self.url, self.url), orologio=lambda: ora[0], dormi=dormi)
        a.ricevute("2026-12-01")
        ora[0] += 1750      # token quasi scaduto: si rinnova senza ridare la password
        a.ricevute("2026-12-01")
        self.assertEqual([x["grant_type"] for x in self.stato.accessi], ["password", "refresh_token"])
        for _ in range(12):
            a.ricevute("2026-12-01")
        self.assertEqual(len(dormite), 1, "al massimo 10 ricerche al minuto")
        ora[0] += 10000     # scaduto anche il rinnovo
        a.ricevute("2026-12-01")
        self.assertEqual(self.stato.accessi[-1]["grant_type"], "password")


if __name__ == "__main__":
    logging.basicConfig(level=logging.ERROR)
    unittest.main(verbosity=2)
