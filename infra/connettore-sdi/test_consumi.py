"""Consumi Openapi del connettore SDI, senza database né rete: python -m unittest test_consumi"""
import datetime as dt
import unittest
from unittest import mock

import connettore_sdi as c


class DbFinto:
    def __init__(self, chiave):
        self.chiave = chiave
        self.scritti = []

    def rpc(self, nome, parametri=None):
        if nome == "sdi_chiave_consumi":
            return self.chiave
        if nome == "sdi_registra_consumi":
            self.scritti.append(parametri)
            return None
        raise AssertionError(nome)


CHIAVE = {"account": "negozio@example.com", "api_key": "chiave0123456789", "ambiente": "prova", "da_aggiornare": True}


class TestConsumi(unittest.TestCase):
    def connettore(self, chiave):
        db = DbFinto(chiave)
        return c.Connettore(db, None, None), db

    def test_legge_credito_e_contatori(self):
        conn, db = self.connettore(dict(CHIAVE))
        chiamate = []

        def risposta(metodo, url, intestazioni, corpo=None, grezza=False):
            chiamate.append((url, intestazioni["Authorization"]))
            if url.endswith("/credit"):
                return {"data": {"credit": 18.4}}
            return {"data": {"POST:test.invoice.openapi.com/IT-invoices": {"counter": 12, "paid": 0, "limit": 50}}}

        with mock.patch.object(c, "richiesta", risposta):
            conn.aggiorna_consumi(dt.date(2026, 12, 22))
        self.assertEqual([u for u, _ in chiamate], ["https://test.oauth.openapi.com/credit",
                                                    "https://test.oauth.openapi.com/counters/month/2026-12"])
        self.assertTrue(chiamate[0][1].startswith("Basic "))
        self.assertEqual(db.scritti[0]["p_errore"], "")
        self.assertEqual(db.scritti[0]["p_consumi"]["credito"], 18.4)
        self.assertEqual(db.scritti[0]["p_consumi"]["contatori"]["POST:test.invoice.openapi.com/IT-invoices"]["limit"], 50)

    def test_niente_se_non_serve(self):
        for chiave in (None, dict(CHIAVE, da_aggiornare=False)):
            conn, db = self.connettore(chiave)
            with mock.patch.object(c, "richiesta", side_effect=AssertionError("nessuna chiamata")):
                conn.aggiorna_consumi()
            self.assertEqual(db.scritti, [])

    def test_chiave_rifiutata(self):
        conn, db = self.connettore(dict(CHIAVE, ambiente="produzione"))
        with mock.patch.object(c, "richiesta", side_effect=c.ErroreHttp(401, "Unauthorized")):
            conn.aggiorna_consumi()
        self.assertIsNone(db.scritti[0]["p_consumi"])
        self.assertIn("ricollegare", db.scritti[0]["p_errore"])


if __name__ == "__main__":
    unittest.main()
