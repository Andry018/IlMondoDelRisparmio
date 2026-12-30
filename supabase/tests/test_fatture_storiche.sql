-- Archivio delle fatture precedenti al gestionale (migrazione 20261224000000_fatture_storiche.sql)
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id) values
    ('00000000-0000-0000-0032-0000000000a1'),   -- amministratore
    ('00000000-0000-0000-0032-0000000000b1');   -- cassiere
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0032-0000000000a1', 'Admin Storico', 'amministratore'),
    ('00000000-0000-0000-0032-0000000000b1', 'Cassa Storico', 'cassiere');

create temp table prima_piva as select partita_iva from impostazioni;
update impostazioni set partita_iva = 'IT01234567890';
grant select on prima_piva to authenticated;

set role authenticated;

select test.come('00000000-0000-0000-0032-0000000000b1');
select test.errore($$select importa_fattura_storica('<x/>')$$, 'non autorizzato');
select test.errore($$select fattura_storica_xml(gen_random_uuid())$$, 'non autorizzato');

select test.come('00000000-0000-0000-0032-0000000000a1');
do $$
declare
    -- Emessa dal negozio, con prefisso di namespace e dichiarazione XML (come quelle di SystemApp)
    emessa text := $x$<?xml version="1.0" encoding="UTF-8"?>
<p:FatturaElettronica versione="FPR12" xmlns:p="http://ivaservizi.agenziaentrate.gov.it/docs/xsd/fatture/v1.2">
  <FatturaElettronicaHeader>
    <CedentePrestatore><DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>01234567890</IdCodice></IdFiscaleIVA>
      <Anagrafica><Denominazione>Negozio di prova Srl</Denominazione></Anagrafica></DatiAnagrafici></CedentePrestatore>
    <CessionarioCommittente><DatiAnagrafici><CodiceFiscale>RSSMRA80A01H501U</CodiceFiscale>
      <Anagrafica><Nome>Mario</Nome><Cognome>Rossi</Cognome></Anagrafica></DatiAnagrafici></CessionarioCommittente>
  </FatturaElettronicaHeader>
  <FatturaElettronicaBody>
    <DatiGenerali><DatiGeneraliDocumento><TipoDocumento>TD01</TipoDocumento><Divisa>EUR</Divisa>
      <Data>2024-03-15</Data><Numero>12/2024</Numero><ImportoTotaleDocumento>134.20</ImportoTotaleDocumento></DatiGeneraliDocumento></DatiGenerali>
    <DatiBeniServizi>
      <DatiRiepilogo><AliquotaIVA>22.00</AliquotaIVA><ImponibileImporto>100.00</ImponibileImporto><Imposta>22.00</Imposta></DatiRiepilogo>
      <DatiRiepilogo><AliquotaIVA>10.00</AliquotaIVA><ImponibileImporto>11.10</ImponibileImporto><Imposta>1.11</Imposta></DatiRiepilogo>
    </DatiBeniServizi>
  </FatturaElettronicaBody>
</p:FatturaElettronica>$x$;
    -- Ricevuta da un fornitore, namespace predefinito, senza totale documento
    ricevuta text := $x$<FatturaElettronica xmlns="http://ivaservizi.agenziaentrate.gov.it/docs/xsd/fatture/v1.2" versione="FPR12">
  <FatturaElettronicaHeader>
    <CedentePrestatore><DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>09876543210</IdCodice></IdFiscaleIVA>
      <Anagrafica><Denominazione>Fornitore Detersivi Spa</Denominazione></Anagrafica></DatiAnagrafici></CedentePrestatore>
    <CessionarioCommittente><DatiAnagrafici><IdFiscaleIVA><IdPaese>IT</IdPaese><IdCodice>01234567890</IdCodice></IdFiscaleIVA>
      <Anagrafica><Denominazione>Negozio di prova Srl</Denominazione></Anagrafica></DatiAnagrafici></CessionarioCommittente>
  </FatturaElettronicaHeader>
  <FatturaElettronicaBody>
    <DatiGenerali><DatiGeneraliDocumento><TipoDocumento>TD01</TipoDocumento><Divisa>EUR</Divisa>
      <Data>2023-11-02</Data><Numero>FT-998</Numero></DatiGeneraliDocumento></DatiGenerali>
    <DatiBeniServizi><DatiRiepilogo><AliquotaIVA>22.00</AliquotaIVA><ImponibileImporto>50.005</ImponibileImporto><Imposta>11.00</Imposta></DatiRiepilogo></DatiBeniServizi>
  </FatturaElettronicaBody>
</FatturaElettronica>$x$;
    r jsonb;
    f record;
begin
    r := importa_fattura_storica(emessa, 'IT01234567890_00012.xml', 'systemapp');
    assert r ->> 'esito' = 'importata' and r ->> 'direzione' = 'emessa', format('emessa: %s', r);
    select * into f from fatture_storiche where id = (r ->> 'id')::uuid;
    assert f.numero = '12/2024' and f.data = '2024-03-15' and f.tipo_documento = 'TD01', format('dati: %s', row_to_json(f));
    assert f.cedente = 'Negozio di prova Srl' and f.cessionario = 'Mario Rossi'
           and f.cessionario_id = 'RSSMRA80A01H501U', format('parti: %s', row_to_json(f));
    assert f.imponibile = 11110 and f.imposta = 2311 and f.totale = 13420, format('importi: %s', row_to_json(f));
    assert f.xml not like '<?xml%' and f.fonte = 'systemapp', 'xml senza dichiarazione';

    r := importa_fattura_storica(ricevuta, 'IT09876543210_abc.xml.p7m', 'aruba');
    assert r ->> 'esito' = 'importata' and r ->> 'direzione' = 'ricevuta', format('ricevuta: %s', r);
    select * into f from fatture_storiche where id = (r ->> 'id')::uuid;
    assert f.imponibile = 5001 and f.imposta = 1100 and f.totale = 6101, format('senza totale: %s', row_to_json(f));

    -- La stessa fattura da un'altra fonte (Aruba dopo SystemApp): non si duplica
    r := importa_fattura_storica(replace(emessa, '  ', ' '), 'copia_aruba.xml', 'aruba');
    assert r ->> 'esito' = 'gia_presente' and r ->> 'numero' = '12/2024', format('doppione: %s', r);
    assert (select count(*) from fatture_storiche) = 2, 'due fatture';

    -- File che non sono fatture: scartati senza errore
    r := importa_fattura_storica('<ns2:RicevutaConsegna xmlns:ns2="http://ivaservizi.agenziaentrate.gov.it/docs/xsd/fatture/v1.0"><IdentificativoSdI>1</IdentificativoSdI></ns2:RicevutaConsegna>', 'x_RC_001.xml');
    assert r ->> 'esito' = 'scartata' and r ->> 'motivo' like 'non è una fattura%', format('ricevuta SDI: %s', r);
    r := importa_fattura_storica('non è xml <', 'rotto.xml');
    assert r ->> 'esito' = 'scartata' and r ->> 'motivo' = 'XML non leggibile', format('rotto: %s', r);
    r := importa_fattura_storica(replace(ricevuta, '<Numero>FT-998</Numero>', ''), 'senza_numero.xml');
    assert r ->> 'esito' = 'scartata' and r ->> 'motivo' like 'mancano%', format('senza numero: %s', r);
end $$;

-- Elenco e XML
do $$
declare v record;
begin
    select * into v from v_fatture_storiche where numero = 'FT-998';
    assert v.controparte = 'Fornitore Detersivi Spa' and v.fonte = 'aruba', format('vista: %s', row_to_json(v));
    assert fattura_storica_xml(v.id) like '%FT-998%', 'xml';
end $$;
select test.errore($$select fattura_storica_xml(gen_random_uuid())$$, 'non presente nell''archivio');

-- Il cassiere non vede l'archivio
select test.come('00000000-0000-0000-0032-0000000000b1');
do $$ begin
    assert (select count(*) from v_fatture_storiche) = 0, 'cassiere: niente';
end $$;
reset role;

update impostazioni set partita_iva = (select partita_iva from prima_piva);
delete from fatture_storiche;

\echo 'test_fatture_storiche: superati'
