-- Fatture con Aruba: configurazione, trasmittente nell'XML, invio a mano, fatture dei fornitori dal file.
-- Migrazione 20261230100000_fatture_aruba.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

create temporary table prima as select * from impostazioni;
update impostazioni set ragione_sociale = 'Negozio Aruba', partita_iva = '01234567890', indirizzo = 'Via 1', cap = '00100', comune = 'Roma';
insert into auth.users (id) values ('00000000-0000-0000-00a7-0000000000a1'), ('00000000-0000-0000-00a7-0000000000a2'),
    ('00000000-0000-0000-00a7-0000000000b1');
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-00a7-0000000000a1', 'Admin Aruba', 'amministratore'),
    ('00000000-0000-0000-00a7-0000000000a2', 'Resp Aruba', 'responsabile'),
    ('00000000-0000-0000-00a7-0000000000b1', 'Cassa Aruba', 'cassiere');
insert into clienti (id, ragione_sociale, partita_iva, indirizzo, cap, comune) values
    ('00000000-0000-0000-00a7-0000000000e1', 'Cliente Aruba', '09876543210', 'Via 2', '00100', 'Roma');
delete from configurazione_sdi;
delete from connettore_sdi;
update fatture_sdi set stato = 'consegnata' where stato <> 'consegnata';

do $$
begin
    assert testo_fattura('Caffè “100%” – 1 € l’uno') = 'Caffè "100%" - 1 EUR l''uno', testo_fattura('Caffè “100%” – 1 € l’uno');
    assert testo_fattura('Kovač ™ … 日 <a>&amp;</a>') = 'Kovac TM ... ? <a>&amp;</a>', testo_fattura('Kovač ™ … 日 <a>&amp;</a>');
    assert testo_fattura('perche' || U&'\0301') = 'perché', 'accento staccato';
end $$;
set role authenticated;
select test.come('00000000-0000-0000-00a7-0000000000a2');
select test.errore($$select salva_configurazione_sdi('{"fornitore": "aruba_manuale"}')$$, 'non autorizzato');
select test.come('00000000-0000-0000-00a7-0000000000a1');
select test.errore($$select salva_configurazione_sdi('{"fornitore": "altro"}')$$, 'non valido');
select test.errore($$select salva_configurazione_sdi('{"fornitore": "aruba", "utente": "negozio"}')$$, 'nome utente e password');
select test.errore($$select sdi_passive_mancanti('[]')$$, 'permission denied');
select test.errore($$select registra_passiva_da_xml('', '', '')$$, 'permission denied');
select test.errore($$select fattura_xml_base(null)$$, 'permission denied');
select test.errore($$select fornitore_sdi()$$, 'permission denied');

-- La password non torna mai; lasciata vuota resta quella salvata, ma solo per lo stesso utente e ambiente
do $$
declare s jsonb := salva_configurazione_sdi('{"fornitore": "aruba", "utente": " negozio ", "password": "segreta è 1", "ambiente": "produzione"}');
begin
    assert s ->> 'fornitore' = 'aruba' and s ->> 'utente' = 'negozio' and s ->> 'token' is null, s::text;
    assert position('segreta' in s::text) = 0, 'password nello stato';
    assert not (consumi_sdi() ->> 'collegato')::boolean, 'consumi solo con Openapi';
    perform salva_configurazione_sdi('{"fornitore": "aruba", "utente": "negozio", "ambiente": "produzione"}');
end $$;
select test.errore($$select salva_configurazione_sdi('{"fornitore": "aruba", "utente": "altro", "ambiente": "produzione"}')$$, 'nome utente e password');
select test.errore($$select salva_configurazione_sdi('{"fornitore": "aruba", "utente": "negozio", "ambiente": "prova"}')$$, 'nome utente e password');
reset role;
set role service_role;
do $$ begin assert sdi_configurazione() ->> 'password' = 'segreta è 1', sdi_configurazione()::text; end $$;
reset role;

-- A mano: fattura con Aruba come trasmittente, esiti segnati dalla gestione
set role authenticated;
select salva_configurazione_sdi('{"fornitore": "aruba_manuale"}');
create temporary table f as select emetti_fattura('{"cliente_id": "00000000-0000-0000-00a7-0000000000e1",
    "righe": [{"descrizione": "Prova", "quantita": 1000, "prezzo_unitario": 1220, "aliquota_bp": 2200}]}') as id;
grant select on f to service_role;
do $$
declare v uuid := (select id from f);
begin
    assert fattura_xml(v) like '%<IdTrasmittente><IdPaese>IT</IdPaese><IdCodice>01879020517</IdCodice></IdTrasmittente>%', 'trasmittente';
    assert fattura_xml(v) like '%<CedentePrestatore>%<IdCodice>01234567890</IdCodice>%', 'il cedente resta il negozio';
    assert fattura_xml(v) = (select xml from fatture_sdi where documento_id = v), 'XML in coda uguale';
    assert stato_sdi() -> 'avvisi' ? '1 fattura da caricare sul sito di Aruba', stato_sdi()::text;
    update clienti set indirizzo = 'Via Corretta' where id = '00000000-0000-0000-00a7-0000000000e1';
    assert segna_fattura_aruba(v, 'caricata') = 'inviata', 'caricata';
    assert (select xml from fatture_sdi where documento_id = v) like '%Via Corretta%', 'si tiene il file caricato davvero';
    assert jsonb_array_length(stato_sdi() -> 'avvisi') = 0, 'niente altro da caricare';
    assert segna_fattura_aruba(v, 'da_caricare') = 'da_inviare', 'ripensamento';
    perform segna_fattura_aruba(v, 'caricata');
    assert segna_fattura_aruba(v, 'scartata', 'codice errato') = 'scartata', 'scartata';
    assert (select ultimo_errore from fatture_sdi where documento_id = v) = 'codice errato', 'motivo';
    perform rigenera_fattura_sdi(v);
    perform segna_fattura_aruba(v, 'caricata');
    assert segna_fattura_aruba(v, 'consegnata') = 'consegnata', 'consegnata';
    assert (select stato_sdi::text from documenti where id = v) = 'consegnata', 'stato del documento';
end $$;
select test.errore($$select segna_fattura_aruba((select id from f), 'da_caricare')$$, 'Non si può segnare');
select test.errore($$select segna_fattura_aruba((select id from f), 'boh')$$, 'Non si può segnare');
select test.come('00000000-0000-0000-00a7-0000000000b1');
select test.errore($$select segna_fattura_aruba((select id from f), 'caricata')$$, 'non autorizzato');
select test.errore($$select importa_fattura_passiva('<a/>', 'a.xml')$$, 'non autorizzato');
reset role;

-- Una fattura spedita dal programma non si segna a mano, e mentre è in invio non si cambia servizio
update fatture_sdi set stato = 'inviata', openapi_id = 'IT01879020517_z.xml.p7m' where documento_id = (select id from f);
set role service_role;
do $$ begin assert (select count(*) from sdi_in_attesa()) = 1, 'Aruba chiede le sue'; end $$;
reset role;
set role authenticated;
select test.come('00000000-0000-0000-00a7-0000000000a1');
select test.errore($$select segna_fattura_aruba((select id from f), 'consegnata')$$, 'inviata il programma');
select salva_configurazione_sdi('{"token": "tokenditrentacaratteri0123456789"}');
reset role;
set role service_role;
do $$ begin assert (select count(*) from sdi_in_attesa()) = 0, 'Openapi non chiede quelle di Aruba'; end $$;
reset role;
update fatture_sdi set stato = 'invio_in_corso' where documento_id = (select id from f);
set role authenticated;
select test.errore($$select salva_configurazione_sdi('{"fornitore": "aruba_manuale"}')$$, 'in invio proprio adesso');
do $$ begin
    assert fattura_xml((select id from f)) like '%<IdTrasmittente><IdPaese>IT</IdPaese><IdCodice>01234567890</IdCodice>%', 'Openapi come prima';
end $$;
reset role;
update fatture_sdi set stato = 'consegnata' where documento_id = (select id from f);

-- Fatture dei fornitori dal file
create function test.passiva(p_numero text, p_cliente text, p_fornitore text default '22222222222') returns text language sql as $$
    select '<?xml version="1.0" encoding="UTF-8"?><p:FatturaElettronica xmlns:p="urn:x"><FatturaElettronicaHeader><CedentePrestatore>'
        || '<DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>' || p_fornitore || '</IdCodice></IdFiscaleIVA><Anagrafica>'
        || '<Nome>Mario</Nome><Cognome>Rossi</Cognome></Anagrafica></DatiAnagrafici></CedentePrestatore><CessionarioCommittente>'
        || '<DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>' || p_cliente || '</IdCodice></IdFiscaleIVA></DatiAnagrafici>'
        || '</CessionarioCommittente></FatturaElettronicaHeader><FatturaElettronicaBody><DatiGenerali><DatiGeneraliDocumento>'
        || '<TipoDocumento>TD01</TipoDocumento><Data>2026-12-05</Data><Numero>' || p_numero || '</Numero></DatiGeneraliDocumento>'
        || '</DatiGenerali><DatiBeniServizi><DettaglioLinee><NumeroLinea>1</NumeroLinea><Descrizione>Merce</Descrizione>'
        || '<Quantita>2.00</Quantita><PrezzoUnitario>5.00</PrezzoUnitario><PrezzoTotale>10.00</PrezzoTotale><AliquotaIVA>22.00</AliquotaIVA>'
        || '</DettaglioLinee><DatiRiepilogo><AliquotaIVA>22.00</AliquotaIVA><ImponibileImporto>10.00</ImponibileImporto><Imposta>2.20</Imposta>'
        || '</DatiRiepilogo></DatiBeniServizi></FatturaElettronicaBody></p:FatturaElettronica>'
$$;
grant execute on function test.passiva(text, text, text) to authenticated;
set role authenticated;
select test.come('00000000-0000-0000-00a7-0000000000a2');
do $$
declare r jsonb := importa_fattura_passiva(test.passiva('AR/9', '01234567890'), 'fattura.xml', true);
begin
    assert r ->> 'esito' = 'nuova' and r ->> 'fornitore' = 'Mario Rossi' and (r ->> 'totale')::int = 1220, r::text;
    assert not exists (select 1 from fatture_passive where numero = 'AR/9'), 'il controllo non registra niente';
end $$;
do $$
declare r jsonb := importa_fattura_passiva(test.passiva('AR/9', '01234567890'), 'C:\scaricati\fattura.xml');
begin
    assert r ->> 'esito' = 'importata' and (r ->> 'righe')::int = 1, r::text;
    assert (select fornitore_nome || ' ' || totale || ' ' || numero from fatture_passive where id = (r ->> 'id')::uuid) = 'Mario Rossi 1220 AR/9', 'dati';
    assert exists (select 1 from v_fatture_passive_da_caricare where id = (r ->> 'id')::uuid), 'pronta per il carico';
    assert importa_fattura_passiva(test.passiva('AR/9', '01234567890'), 'fattura.xml', true) ->> 'esito' = 'gia_presente', 'controllo doppione';
    -- stessa fattura da un altro file; stesso nome ma altra fattura
    assert importa_fattura_passiva(test.passiva('AR/9', '01234567890'), 'IT22222222222_abcde.xml.p7m') ->> 'esito' = 'gia_presente', 'doppione';
    assert importa_fattura_passiva(test.passiva('AR/10', '01234567890'), 'fattura.xml') ->> 'esito' = 'importata', 'altra fattura';
    assert importa_fattura_passiva(test.passiva('AR/11', '55555555555'), 'x.xml') ->> 'motivo' = 'non è intestata al negozio', 'altrui';
    assert importa_fattura_passiva(test.passiva('AR/12', '09876543210', '01234567890'), 'x.xml') ->> 'motivo' = 'è una fattura emessa dal negozio', 'emessa';
    assert importa_fattura_passiva('<ricevuta/>', 'x.xml') ->> 'esito' = 'scartata', 'non è una fattura';
    assert importa_fattura_passiva('rotto <', 'x.xml') ->> 'esito' = 'scartata', 'rotto';
end $$;
select test.errore($$select importa_fattura_passiva('<a/>', 'a.pdf')$$, 'Nome del file');
reset role;

delete from fatture_passive where fornitore_nome = 'Mario Rossi';
delete from configurazione_sdi;
update impostazioni i set ragione_sociale = p.ragione_sociale, partita_iva = p.partita_iva, indirizzo = p.indirizzo, cap = p.cap,
       comune = p.comune from prima p;

\echo 'test_fatture_aruba: superati'
