-- Riepilogo delle variazioni dopo un carico e prezzi da rivedere senza ricarico.
-- Migrazione 20261230300000_variazioni_carico.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id) values ('00000000-0000-0000-0091-0000000000a1'), ('00000000-0000-0000-0091-0000000000b1'),
                                   ('00000000-0000-0000-0091-0000000000c1');
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0091-0000000000a1', 'Resp Variazioni', 'responsabile'),
    ('00000000-0000-0000-0091-0000000000b1', 'Cassa Variazioni', 'cassiere'),
    ('00000000-0000-0000-0091-0000000000c1', 'Magazzino Variazioni', 'magazziniere');
insert into fornitori (id, ragione_sociale) values ('00000000-0000-0000-0091-0000000000f1', 'Fornitore Variazioni');
-- Reparto 1: IVA 22%
insert into articoli (id, codice, descrizione, reparto_id, prezzo_vendita, costo_ultimo, ricarico_bp)
select ('00000000-0000-0000-0091-000000000a0' || n)::uuid, 'VAR-' || n, d, 1, p, c, r from (values
    (1, 'A con ricarico',            340, 215, 3000),
    (2, 'B senza ricarico',          300, 150, null),
    (3, 'C costo oltre il prezzo',   300, 150, null),
    (4, 'D costo sceso',             300, 150, null),
    (5, 'E costo uguale',            300, 150, null),
    (6, 'F costo della confezione',  300, 150, null),
    (7, 'G mai avuto un costo',      300,   0, null),
    (8, 'H aumento piccolo',         300, 150, null)) v(n, d, p, c, r);

do $$ begin
    assert prezzo_stesso_guadagno(300, 150, 180, 2200) = 360, 'stesso guadagno';
    -- 1,99 × 1,05 / 1,00 = 2,0895 → 2,09
    assert prezzo_stesso_guadagno(199, 100, 105, 2200) = 209, 'arrotondamento';
    -- Vendeva già in perdita: almeno il pareggio, 2,00 × 1,22
    assert prezzo_stesso_guadagno(100, 150, 200, 2200) = 244, 'mai sotto il pareggio';
    assert prezzo_stesso_guadagno(100, 0, 200, 2200) = 244, 'senza costo di prima: pareggio';
end $$;

set role authenticated;
select test.come('00000000-0000-0000-0091-0000000000c1');
-- L'articolo B compare due volte: vale il costo dell'ultima riga
select carico_magazzino('{"fornitore_id": "00000000-0000-0000-0091-0000000000f1", "numero_esterno": "VAR-F1", "righe": [
    {"articolo_id": "00000000-0000-0000-0091-000000000a01", "quantita": 6000, "costo_unitario": 250},
    {"articolo_id": "00000000-0000-0000-0091-000000000a02", "quantita": 6000, "costo_unitario": 160},
    {"articolo_id": "00000000-0000-0000-0091-000000000a02", "quantita": 2000, "costo_unitario": 180},
    {"articolo_id": "00000000-0000-0000-0091-000000000a03", "quantita": 1000, "costo_unitario": 400},
    {"articolo_id": "00000000-0000-0000-0091-000000000a04", "quantita": 1000, "costo_unitario": 100},
    {"articolo_id": "00000000-0000-0000-0091-000000000a05", "quantita": 1000, "costo_unitario": 150},
    {"articolo_id": "00000000-0000-0000-0091-000000000a06", "quantita": 1000, "costo_unitario": 1800},
    {"articolo_id": "00000000-0000-0000-0091-000000000a07", "quantita": 1000, "costo_unitario": 120},
    {"articolo_id": "00000000-0000-0000-0091-000000000a08", "quantita": 1000, "costo_unitario": 151}]}');

do $$
declare
    v_doc uuid := (select id from documenti where numero_esterno = 'VAR-F1');
    r record;
begin
    assert (select count(*) from variazioni_carico(v_doc)) = 8, 'un articolo per riga, anche quelli uguali';
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-1';
    assert r.costo_prima = 215 and r.costo_ora = 250 and r.prezzo_attuale = 340 and r.prezzo_proposto = 397
       and not r.in_perdita and not r.sospetto and r.aliquota_bp = 2200, format('A: %s', r);
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-2';
    assert r.costo_prima = 150 and r.costo_ora = 180 and r.quantita = 8000 and r.prezzo_proposto = 360, format('B: %s', r);
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-3';
    assert r.in_perdita and not r.sospetto and r.prezzo_proposto = 800, format('C: %s', r);
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-4';
    assert r.costo_prima = 150 and r.costo_ora = 100 and r.prezzo_proposto = 200 and not r.in_perdita, format('D: %s', r);
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-5';
    assert r.costo_prima = 150 and r.costo_ora = 150 and r.prezzo_proposto = 300, format('E: %s', r);
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-6';
    assert r.sospetto and r.in_perdita, format('F: %s', r);
    select * into r from variazioni_carico(v_doc) where codice = 'VAR-7';
    assert r.costo_prima = 0 and r.costo_ora = 120 and r.prezzo_proposto is null and not r.sospetto, format('G: %s', r);
end $$;
select test.errore($$select * from variazioni_carico('00000000-0000-0000-0091-0000000000ff')$$, 'inesistente');

select test.come('00000000-0000-0000-0091-0000000000a1');
do $$ begin
    -- D costa meno, E è uguale, H è salito di un centesimo: niente avviso. G sta sopra il pareggio
    assert (select string_agg(codice, ',' order by codice) from v_prezzi_da_rivedere where codice like 'VAR-%')
         = 'VAR-1,VAR-2,VAR-3,VAR-6', (select string_agg(codice, ',' order by codice) from v_prezzi_da_rivedere where codice like 'VAR-%');
    assert (select prezzo_proposto = 360 and ricarico_usato_bp is null and ricarico_bp is null and differenza = 60 and da_rivedere
              from proposta_prezzi('{"testo": "VAR-2"}')), 'anteprima senza ricarico';
    assert not exists (select 1 from proposta_prezzi('{"testo": "VAR-5"}')), 'senza ricarico e niente da rivedere: fuori';
    assert (select prezzo_proposto = 285 from proposta_prezzi('{"testo": "VAR-2", "ricarico_predefinito_bp": 3000}')),
           'il ricarico indicato ha la precedenza';
    -- Applicato un prezzo e confermato l'altro: escono tutti e due
    assert (select applica_prezzi('[{"articolo_id": "00000000-0000-0000-0091-000000000a02", "prezzo_vendita": 360},
        {"articolo_id": "00000000-0000-0000-0091-000000000a03", "prezzo_vendita": 300}]')) = 2, 'due prezzi';
    assert (select string_agg(codice, ',' order by codice) from v_prezzi_da_rivedere where codice like 'VAR-%')
         = 'VAR-1,VAR-6', 'rivisti';
    -- Il riepilogo riaperto dopo tiene il costo di prima e mostra il prezzo di adesso
    assert (select costo_prima = 150 and prezzo_prima = 300 and prezzo_attuale = 360
              from variazioni_carico((select id from documenti where numero_esterno = 'VAR-F1')) where codice = 'VAR-2'), 'riaperto';
end $$;

select test.come('00000000-0000-0000-0091-0000000000b1');
select test.errore($$select * from variazioni_carico('00000000-0000-0000-0091-0000000000ff')$$, 'non autorizzato');
reset role;

\echo 'test_variazioni_carico: superati'
