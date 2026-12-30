-- Giacenze sotto zero, guadagno, andamento di un articolo.
-- Migrazione 20261229200000_giacenze_guadagno_andamento.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id) values ('00000000-0000-0000-0098-0000000000a1'), ('00000000-0000-0000-0098-0000000000b1'),
                                   ('00000000-0000-0000-0098-0000000000c1');
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0098-0000000000a1', 'Resp G', 'responsabile'),
    ('00000000-0000-0000-0098-0000000000b1', 'Mag G', 'magazziniere'),
    ('00000000-0000-0000-0098-0000000000c1', 'Cass G', 'cassiere');
insert into terminali (id, descrizione) values ('CASSA-G', 'Prova guadagno');
insert into articoli (id, codice, descrizione, reparto_id, prezzo_vendita, costo_ultimo, attivo) values
    ('00000000-0000-0000-0098-000000000a01', 'ZG1', 'Guadagno uno',   (select min(id) from reparti), 1220, 400, true),
    ('00000000-0000-0000-0098-000000000a02', 'ZG2', 'Guadagno due',   (select min(id) from reparti), 122,  150, true),
    ('00000000-0000-0000-0098-000000000a03', 'ZG3', 'Guadagno senza costo', (select min(id) from reparti), 122, 0, true),
    ('00000000-0000-0000-0098-000000000a04', 'ZG4', 'Guadagno tolto', (select min(id) from reparti), 122,  50, false);
insert into articoli_barcode values ('80980000011', '00000000-0000-0000-0098-000000000a01');
-- Il costo di ZG1 era 400 fino al 1/3/1985, poi 500
update articoli_prezzi set cambiato_at = '1980-01-01Z' where articolo_id = '00000000-0000-0000-0098-000000000a01';
insert into articoli_prezzi (articolo_id, prezzo_vendita, costo_ultimo, origine, cambiato_at)
values ('00000000-0000-0000-0098-000000000a01', 1220, 500, 'modifica', '1985-03-01Z');

insert into vendite (id, tipo, stato, terminale_id, data_ora, totale) values
    ('00000000-0000-0000-0098-000000000001', 'vendita', 'completata', 'CASSA-G', '1985-01-10T10:00Z', 2440),
    ('00000000-0000-0000-0098-000000000002', 'vendita', 'completata', 'CASSA-G', '1985-03-10T10:00Z', 1708),
    ('00000000-0000-0000-0098-000000000003', 'reso',    'completata', 'CASSA-G', '1985-03-11T10:00Z', 1220),
    ('00000000-0000-0000-0098-000000000004', 'vendita', 'annullata',  'CASSA-G', '1985-03-12T10:00Z', 1220),
    -- 31/3 alle 22:30 UTC: a Roma, con l'ora legale, è già aprile
    ('00000000-0000-0000-0098-000000000005', 'vendita', 'completata', 'CASSA-G', '1985-03-31T22:30Z', 1220),
    ('00000000-0000-0000-0098-000000000006', 'vendita', 'completata', 'CASSA-G', now(), 122);
insert into vendite_righe (vendita_id, riga, articolo_id, descrizione, quantita, prezzo_unitario, totale, aliquota_bp, numero_reparto) values
    ('00000000-0000-0000-0098-000000000001', 1, '00000000-0000-0000-0098-000000000a01', 'Uno', 2000, 1220, 2440, 2200, 1),
    ('00000000-0000-0000-0098-000000000002', 1, '00000000-0000-0000-0098-000000000a01', 'Uno', 1000, 1220, 1220, 2200, 1),
    ('00000000-0000-0000-0098-000000000002', 2, '00000000-0000-0000-0098-000000000a02', 'Due', 1000, 122,  122,  2200, 1),
    ('00000000-0000-0000-0098-000000000002', 3, '00000000-0000-0000-0098-000000000a03', 'Senza', 1000, 122, 122, 2200, 1),
    ('00000000-0000-0000-0098-000000000002', 4, null, 'Generi vari', 1000, 244, 244, 2200, 1),
    ('00000000-0000-0000-0098-000000000003', 1, '00000000-0000-0000-0098-000000000a01', 'Uno', 1000, 1220, 1220, 2200, 1),
    ('00000000-0000-0000-0098-000000000004', 1, '00000000-0000-0000-0098-000000000a01', 'Uno', 1000, 1220, 1220, 2200, 1),
    ('00000000-0000-0000-0098-000000000005', 1, '00000000-0000-0000-0098-000000000a01', 'Uno', 1000, 1220, 1220, 2200, 1),
    ('00000000-0000-0000-0098-000000000006', 1, '00000000-0000-0000-0098-000000000a02', 'Due', 9000000, 122, 122, 2200, 1);
insert into movimenti_magazzino (articolo_id, causale, quantita, costo_unitario) values
    ('00000000-0000-0000-0098-000000000a01', 'carico_fornitore', 3000, 500),
    ('00000000-0000-0000-0098-000000000a01', 'scarico_interno', -5000, null),
    ('00000000-0000-0000-0098-000000000a02', 'scarico_interno', -1000, null),
    ('00000000-0000-0000-0098-000000000a03', 'rettifica_inventario', 1000, null),
    ('00000000-0000-0000-0098-000000000a04', 'scarico_interno', -1000, null);

set role authenticated;
select test.come('00000000-0000-0000-0098-0000000000c1');
select test.errore('select giacenze_da_controllare()', 'non autorizzato');
select test.errore($$select guadagno('1985-01-01', '1985-12-31')$$, 'non autorizzato');
select test.errore($$select andamento_articolo('00000000-0000-0000-0098-000000000a01')$$, 'non autorizzato');

select test.come('00000000-0000-0000-0098-0000000000b1');
select test.errore($$select guadagno('1985-01-01', '1985-12-31')$$, 'non autorizzato');
do $$
declare
    r jsonb := giacenze_da_controllare(2000);
    v_codici text[];
begin
    select array_agg(x ->> 'codice' order by o) into v_codici
      from jsonb_array_elements(r -> 'righe') with ordinality t(x, o) where x ->> 'codice' like 'ZG%';
    assert v_codici = array['ZG2', 'ZG1'], 'sotto zero e attivi, prima i più venduti: ' || v_codici::text;
    assert (r ->> 'articoli')::int = jsonb_array_length(r -> 'righe'), 'conteggio';
    assert exists (select 1 from jsonb_array_elements(r -> 'righe') x where x -> 'barcode' = '["80980000011"]'), 'barcode';
    -- La conta toglie l'articolo dall'elenco
    assert rettifica_inventario('00000000-0000-0000-0098-000000000a02', 0) = 1000, 'rettifica';
    assert (giacenze_da_controllare(1) ->> 'articoli')::int = (r ->> 'articoli')::int - 1, 'uno in meno';
end $$;

select test.come('00000000-0000-0000-0098-0000000000a1');
select test.errore($$select guadagno('1985-02-01', '1985-01-01')$$, 'Periodo non valido');
do $$
declare
    r jsonb := guadagno('1985-01-01', '1985-03-31');
    a jsonb;
begin
    -- ZG1: gennaio 2000 - 800; marzo 1000 - 500 e reso; ZG2: 100 - 150
    assert r -> 'totale' = '{"netto": 2100, "costo": 950, "guadagno": 1150, "senza_costo": 366}', 'totale: ' || (r -> 'totale')::text;
    assert r -> 'mesi' = '[{"mese": "1985-01-01", "netto": 2000, "costo": 800, "guadagno": 1200, "senza_costo": 0},
                           {"mese": "1985-03-01", "netto": 100, "costo": 150, "guadagno": -50, "senza_costo": 366}]', 'mesi: ' || (r -> 'mesi')::text;
    assert (r -> 'reparti' -> 0 ->> 'guadagno')::int = 1150 and jsonb_array_length(r -> 'reparti') = 1, 'reparti';
    assert r -> 'articoli' -> 0 ->> 'codice' = 'ZG1' and (r -> 'articoli' -> 0 ->> 'margine_bp')::int = 6000, 'articoli';
    assert r -> 'in_perdita' = '{"articoli": 1, "importo": 50}', 'in perdita';
    assert jsonb_array_length(r -> 'scarsi') = 1 and (r -> 'scarsi' -> 0 ->> 'margine_bp')::int = -5000, 'scarsi';
    assert (guadagno('1985-04-01', '1985-04-30') -> 'totale' ->> 'guadagno')::int = 500, 'giorno di Roma';
    assert (guadagno('1970-01-01', '1970-01-31') -> 'totale' ->> 'guadagno')::int = 0, 'niente vendite';

    a := andamento_articolo('00000000-0000-0000-0098-000000000a01', '1985-04-15');
    assert jsonb_array_length(a -> 'mesi') = 12 and a -> 'mesi' -> 11 = '{"mese": "1985-04-01", "quantita": 1000}', 'mesi articolo';
    assert (a -> 'mesi' -> 8 ->> 'quantita')::int = 2000 and (a -> 'mesi' -> 10 ->> 'quantita')::int = 0, 'mese col reso';
    assert a -> 'anni' = '[{"anno": 1985, "quantita": 3000, "totale": 3660, "guadagno": 1700}]', 'anni: ' || (a -> 'anni')::text;
    assert jsonb_array_length(a -> 'arrivi') = 1 and (a -> 'arrivi' -> 0 ->> 'costo_unitario')::int = 500, 'arrivi';
end $$;
reset role;
