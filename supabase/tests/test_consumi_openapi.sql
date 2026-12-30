-- Consumi Openapi: APIKey salvata dalla gestione, letta solo dal connettore.
-- Migrazione 20261222000000_consumi_openapi.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id) values
    ('00000000-0000-0000-0031-0000000000a1'),   -- amministratore
    ('00000000-0000-0000-0031-0000000000a2'),   -- responsabile
    ('00000000-0000-0000-0031-0000000000b1');   -- cassiere
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0031-0000000000a1', 'Admin consumi', 'amministratore'),
    ('00000000-0000-0000-0031-0000000000a2', 'Resp consumi', 'responsabile'),
    ('00000000-0000-0000-0031-0000000000b1', 'Cassa consumi', 'cassiere');

delete from configurazione_sdi;

set role authenticated;
select test.come('00000000-0000-0000-0031-0000000000a1');

-- Senza account collegato la chiave non si salva
select test.errore($$select salva_chiave_openapi('chiavediprova0123456789')$$, 'Collegare prima');
select test.errore($$select sdi_chiave_consumi()$$, 'permission denied');
select test.errore($$select sdi_registra_consumi('{}', '')$$, 'permission denied');

select salva_configurazione_sdi('{"token": "tokenditrentacaratteri0123456789", "account": "negozio@example.com"}');
select test.errore($$select salva_chiave_openapi('con spazi dentro 123')$$, 'non valida');

-- Solo l'amministratore salva la chiave; il responsabile vede i consumi e chiede l'aggiornamento
select test.come('00000000-0000-0000-0031-0000000000a2');
select test.errore($$select salva_chiave_openapi('chiavediprova0123456789')$$, 'non autorizzato');
select test.come('00000000-0000-0000-0031-0000000000b1');
select test.errore($$select consumi_sdi()$$, 'non autorizzato');
select test.errore($$select richiedi_consumi_sdi()$$, 'non autorizzato');

select test.come('00000000-0000-0000-0031-0000000000a1');
do $$
declare c jsonb := salva_chiave_openapi('chiavediprova0123456789');
begin
    assert (c ->> 'chiave_salvata')::boolean, format('chiave salvata: %s', c);
    assert c::text !~ 'chiavediprova', format('la chiave non torna alla gestione: %s', c);
    assert c -> 'consumi' = 'null'::jsonb, format('ancora niente consumi: %s', c);
end $$;
reset role;

-- Il connettore la legge, scrive i consumi; la gestione li vede
set role service_role;
do $$
declare k jsonb := sdi_chiave_consumi();
begin
    assert k ->> 'api_key' = 'chiavediprova0123456789' and k ->> 'account' = 'negozio@example.com', format('chiave: %s', k);
    assert (k ->> 'da_aggiornare')::boolean, format('da aggiornare: %s', k);
    perform sdi_registra_consumi('{"credito": 18.4}', '');
    assert not (sdi_chiave_consumi() ->> 'da_aggiornare')::boolean, 'appena letti';
end $$;
reset role;

set role authenticated;
select test.come('00000000-0000-0000-0031-0000000000a2');
do $$
declare c jsonb := richiedi_consumi_sdi();
begin
    assert (c -> 'consumi' ->> 'credito')::numeric = 18.4, format('credito: %s', c);
    assert c ->> 'errore' is null, format('errore: %s', c);
end $$;
reset role;

-- Dopo Aggiorna il connettore li rilegge; un errore non cancella gli ultimi letti
set role service_role;
do $$ begin
    assert (sdi_chiave_consumi() ->> 'da_aggiornare')::boolean, 'richiesti dalla gestione';
    perform sdi_registra_consumi(null, 'Openapi rifiuta email o APIKey');
end $$;
reset role;
set role authenticated;
select test.come('00000000-0000-0000-0031-0000000000a1');
do $$
declare c jsonb := consumi_sdi();
begin
    assert c ->> 'errore' = 'Openapi rifiuta email o APIKey', format('errore: %s', c);
    assert (c -> 'consumi' ->> 'credito')::numeric = 18.4, format('consumi tenuti: %s', c);
end $$;

-- Scollegando l'account la chiave sparisce
select rimuovi_configurazione_sdi();
do $$ begin
    assert not (consumi_sdi() ->> 'chiave_salvata')::boolean, 'chiave tolta';
end $$;
reset role;
set role service_role;
do $$ begin
    assert sdi_chiave_consumi() is null, 'niente chiave dopo lo scollegamento';
end $$;
reset role;

\echo 'test_consumi_openapi: superati'
