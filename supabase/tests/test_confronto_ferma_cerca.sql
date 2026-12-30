-- Confronto degli incassi tra anni, merce ferma, ricerca unica.
-- Migrazione 20261229180000_confronto_ferma_cerca.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id) values ('00000000-0000-0000-0099-0000000000a1'), ('00000000-0000-0000-0099-0000000000b1'),
                                   ('00000000-0000-0000-0099-0000000000c1');
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0099-0000000000a1', 'Resp C', 'responsabile'),
    ('00000000-0000-0000-0099-0000000000b1', 'Mag C', 'magazziniere'),
    ('00000000-0000-0000-0099-0000000000c1', 'Cass C', 'cassiere');
insert into terminali (id, descrizione) values ('CASSA-C', 'Prova confronto');

-- Anni lontani dagli altri test: 1990 e 1991. Il 31/12 alle 23:30 UTC è già gennaio a Roma.
insert into vendite (id, tipo, stato, terminale_id, data_ora, totale, rt_matricola, rt_azzeramento, rt_numero) values
    ('00000000-0000-0000-0099-000000000001', 'vendita', 'completata', 'CASSA-C', '1990-01-10T10:00Z', 1000, null, null, null),
    ('00000000-0000-0000-0099-000000000002', 'vendita', 'completata', 'CASSA-C', '1990-03-05T10:00Z', 2000, null, null, null),
    ('00000000-0000-0000-0099-000000000003', 'vendita', 'completata', 'CASSA-C', '1990-03-20T10:00Z', 4000, null, null, null),
    ('00000000-0000-0000-0099-000000000004', 'reso',    'completata', 'CASSA-C', '1990-03-05T11:00Z',  500, null, null, null),
    ('00000000-0000-0000-0099-000000000005', 'vendita', 'annullata',  'CASSA-C', '1990-03-05T12:00Z', 9999, null, null, null),
    ('00000000-0000-0000-0099-000000000006', 'vendita', 'completata', 'CASSA-C', '1990-12-31T23:30Z', 7000, null, null, null),
    ('00000000-0000-0000-0099-000000000007', 'vendita', 'completata', 'CASSA-C', '1991-03-08T10:00Z', 123457, 'RT-C', 9041, 9008);

insert into articoli (id, codice, descrizione, reparto_id, prezzo_vendita, costo_ultimo, attivo) values
    ('00000000-0000-0000-0099-000000000a01', 'ZC1', 'Zuppiera ceramica 100% blu', (select min(id) from reparti), 1500, 333, true),
    ('00000000-0000-0000-0099-000000000a02', 'ZC2', 'Zuppiera ceramica rossa',    (select min(id) from reparti), 1500, 400, true),
    ('00000000-0000-0000-0099-000000000a03', 'ZC3', 'Zuppiera ceramica arrivata', (select min(id) from reparti), 1500, 400, true),
    ('00000000-0000-0000-0099-000000000a04', 'ZC4', 'Zuppiera ceramica finita',   (select min(id) from reparti), 1500, 400, true),
    ('00000000-0000-0000-0099-000000000a05', 'ZC5', 'Zuppiera ceramica tolta',    (select min(id) from reparti), 1500, 400, false);
insert into articoli_barcode values ('80990000012', '00000000-0000-0000-0099-000000000a02');
insert into movimenti_magazzino (articolo_id, causale, quantita, data_ora) values
    ('00000000-0000-0000-0099-000000000a01', 'rettifica_inventario', 1500, now()),
    ('00000000-0000-0000-0099-000000000a02', 'rettifica_inventario', 2000, now()),
    ('00000000-0000-0000-0099-000000000a03', 'carico_fornitore', 2000, now() - interval '1 month'),
    ('00000000-0000-0000-0099-000000000a05', 'rettifica_inventario', 2000, now());
insert into vendite (id, terminale_id, data_ora, totale) values
    ('00000000-0000-0000-0099-000000000008', 'CASSA-C', now() - interval '8 months', 1500);
insert into vendite_righe (vendita_id, riga, articolo_id, descrizione, quantita, prezzo_unitario, totale, aliquota_bp, numero_reparto) values
    ('00000000-0000-0000-0099-000000000008', 1, '00000000-0000-0000-0099-000000000a02', 'Zuppiera', 1000, 1500, 1500, 2200, 1);
insert into clienti (id, cognome, nome, codice) values ('00000000-0000-0000-0099-000000000c01', 'Zanzibarri', 'Ugo', 'CZ9');
insert into fornitori (id, ragione_sociale, partita_iva) values ('00000000-0000-0000-0099-000000000f01', 'Zanzibarri Forniture', '01234599999');

set role authenticated;
select test.come('00000000-0000-0000-0099-0000000000c1');
select test.errore('select incassi_mensili()', 'non autorizzato');
select test.errore('select merce_ferma()', 'non autorizzato');
select test.errore($$select cerca_ovunque('zuppiera')$$, 'non autorizzato');

select test.come('00000000-0000-0000-0099-0000000000b1');
select test.errore('select merce_ferma()', 'non autorizzato');
do $$
declare r jsonb := cerca_ovunque('zanzibarri');
begin
    assert not r ? 'clienti' and not r ? 'fornitori' and not r ? 'scontrini', 'magazziniere: solo articoli';
    assert jsonb_array_length(cerca_ovunque('ZC1') -> 'articoli') = 1, 'magazziniere: articoli';
end $$;

select test.come('00000000-0000-0000-0099-0000000000a1');
select test.errore('select merce_ferma(0)', 'Mesi non validi');
do $$
declare
    r jsonb := incassi_mensili('1991-03-10');
    q jsonb;
begin
    assert (select (x ->> 'incasso')::bigint = 5500 and (x ->> 'scontrini')::int = 2
              from jsonb_array_elements(r -> 'mesi') x where x ->> 'anno' = '1990' and x ->> 'mese' = '3'), 'marzo 1990: resi tolti, annullate escluse';
    assert (select (x ->> 'incasso')::bigint = 7000 from jsonb_array_elements(r -> 'mesi') x
             where x ->> 'anno' = '1991' and x ->> 'mese' = '1'), 'mezzanotte di Roma';
    assert (select (x ->> 'incasso')::bigint = 2500 and (x ->> 'mese_finora')::bigint = 1500
              from jsonb_array_elements(r -> 'finora') x where x ->> 'anno' = '1990'), '1990 fino al 10 marzo';
    assert r ->> 'dal' = '1990-01-10', 'primo giorno';

    r := merce_ferma(6);
    assert (select count(*) from jsonb_array_elements(r -> 'righe') x where x ->> 'codice' like 'ZC%') = 2, 'ferme: ZC1 e ZC2';
    select x into q from jsonb_array_elements(r -> 'righe') x where x ->> 'codice' = 'ZC1';
    assert q ->> 'ultima_vendita' is null and (q ->> 'valore')::bigint = 500, 'mai venduta; 1,5 x 3,33 = 5,00';
    r := merce_ferma(12);
    assert not exists (select 1 from jsonb_array_elements(r -> 'righe') x where x ->> 'codice' = 'ZC2'), 'venduta 8 mesi fa';
    r := merce_ferma(6, 1);
    assert jsonb_array_length(r -> 'righe') = 1 and (r ->> 'articoli')::int >= 2, 'limite solo sulle righe';

    assert (select array_agg(x ->> 'codice') from jsonb_array_elements(cerca_ovunque('ceramica ZUPP', 20) -> 'articoli') x)
           = array['ZC1', 'ZC3', 'ZC4', 'ZC2', 'ZC5'], 'parole in ogni ordine, disattivati in fondo';
    assert (select array_agg(x ->> 'codice') from jsonb_array_elements(cerca_ovunque('100% blu') -> 'articoli') x) = array['ZC1'], '% è una lettera';
    assert (cerca_ovunque('80990000012') -> 'articoli' -> 0 ->> 'codice') = 'ZC2', 'barcode';
    assert (cerca_ovunque('ugo zanzi') -> 'clienti' -> 0 ->> 'nome_completo') = 'Zanzibarri Ugo', 'nome e cognome';
    assert jsonb_array_length(cerca_ovunque('zanzibarri') -> 'fornitori') = 1, 'fornitore';
    assert (cerca_ovunque('9041-9008') -> 'scontrini' -> 0 ->> 'totale')::bigint = 123457, 'numero scontrino';
    assert (cerca_ovunque('1234,57') -> 'scontrini' -> 0 ->> 'rt_numero')::int = 9008, 'importo';
    assert cerca_ovunque(' z ') = '{}'::jsonb, 'una lettera: niente';
end $$;
reset role;
