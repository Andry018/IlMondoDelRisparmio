-- Fatture elettroniche configurate dalla gestione: token Openapi, stato del connettore.
-- Migrazione 20261217000000_configurazione_sdi.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id) values
    ('00000000-0000-0000-0030-0000000000a1'),   -- amministratore
    ('00000000-0000-0000-0030-0000000000a2'),   -- responsabile
    ('00000000-0000-0000-0030-0000000000b1');   -- cassiere
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0030-0000000000a1', 'Admin SDI', 'amministratore'),
    ('00000000-0000-0000-0030-0000000000a2', 'Resp SDI', 'responsabile'),
    ('00000000-0000-0000-0030-0000000000b1', 'Cassa SDI', 'cassiere');

-- Il test parte senza configurazione e senza cicli del connettore (gli altri test non li toccano)
delete from configurazione_sdi;
delete from connettore_sdi;

set role authenticated;

-- Nessun accesso diretto alle tabelle, nemmeno per l'amministratore
select test.come('00000000-0000-0000-0030-0000000000a1');
select test.errore($$select * from configurazione_sdi$$, 'permission denied');
select test.errore($$select * from connettore_sdi$$, 'permission denied');
select test.errore($$select sdi_configurazione()$$, 'permission denied');
select test.errore($$select sdi_registra_ciclo(true, '', '', '')$$, 'permission denied');

-- Non collegato
do $$
declare s jsonb := stato_sdi();
begin
    assert not (s ->> 'collegato')::boolean, format('collegato: %s', s);
    assert s -> 'avvisi' ? 'Fatture elettroniche non collegate: collegare Aruba oppure Openapi', format('avviso: %s', s);
end $$;

-- Solo l'amministratore salva; il responsabile vede lo stato, il cassiere niente
select test.come('00000000-0000-0000-0030-0000000000a2');
select test.errore($$select salva_configurazione_sdi('{"token": "tokenditrentacaratteri0123456789"}')$$, 'non autorizzato');
select test.errore($$select rimuovi_configurazione_sdi()$$, 'non autorizzato');
select stato_sdi();
select test.come('00000000-0000-0000-0030-0000000000b1');
select test.errore($$select stato_sdi()$$, 'non autorizzato');

-- Token e ambiente controllati
select test.come('00000000-0000-0000-0030-0000000000a1');
select test.errore($$select salva_configurazione_sdi('{"token": "corto"}')$$, 'Token Openapi non valido');
select test.errore($$select salva_configurazione_sdi('{"token": "token con spazi in mezzo 0123456789"}')$$, 'Token Openapi non valido');
select test.errore($$select salva_configurazione_sdi('{"token": "tokenditrentacaratteri0123456789", "ambiente": "vero"}')$$, 'Ambiente non valido');
select test.errore($$select salva_configurazione_sdi('{"token": "tokenditrentacaratteri0123456789", "scadenza": "domani"}')$$, 'Scadenza del token non valida');

-- Salvataggio in prova: il token non torna mai intero
do $$
declare s jsonb := salva_configurazione_sdi(jsonb_build_object(
    'token', '  tokenditrentacaratteri0123456789  ', 'ambiente', 'prova',
    'scadenza', (now() + interval '1 year')::text, 'account', 'negozio@example.com'));
begin
    assert (s ->> 'collegato')::boolean and s ->> 'ambiente' = 'prova', format('salvata: %s', s);
    assert s ->> 'token' = '…6789', format('solo le ultime 4: %s', s);
    assert position('tokendi' in s::text) = 0, 'token intero nello stato';
    assert s ->> 'account' = 'negozio@example.com' and s ->> 'aggiornata_da' = 'Admin SDI', format('chi: %s', s);
    assert s -> 'avvisi' ? 'Modalità PROVA: le fatture non arrivano allo SDI', format('prova: %s', s);
    assert s -> 'avvisi' ? 'Il connettore SDI non ha ancora risposto: controllare che il server sia acceso', format('connettore: %s', s);
end $$;
reset role;

-- Il connettore legge token e indirizzo e registra il ciclo
set role service_role;
do $$
declare c jsonb := sdi_configurazione();
begin
    assert c ->> 'token' = 'tokenditrentacaratteri0123456789', format('token senza spazi: %s', c);
    assert c ->> 'url' = 'https://test.invoice.openapi.com', format('url prova: %s', c);
    perform sdi_registra_ciclo(false, 'Openapi rifiuta il token (HTTP 401)', c ->> 'url', 'gestione');
end $$;
reset role;

set role authenticated;
select test.come('00000000-0000-0000-0030-0000000000a1');
do $$
declare s jsonb := stato_sdi();
begin
    assert s -> 'connettore' ->> 'fonte' = 'gestione' and not (s -> 'connettore' ->> 'esito')::boolean, format('ciclo: %s', s);
    assert s -> 'avvisi' ? 'Connettore SDI: Openapi rifiuta il token (HTTP 401)', format('avviso ciclo: %s', s);
end $$;

-- Produzione, token in scadenza
select salva_configurazione_sdi(jsonb_build_object('token', 'altrotokendiproduzione0123456789ABCD',
    'ambiente', 'produzione', 'scadenza', (now() + interval '10 days')::text));
do $$
declare s jsonb := stato_sdi();
begin
    assert s ->> 'ambiente' = 'produzione' and s ->> 'token' = '…ABCD', format('produzione: %s', s);
    assert not (s -> 'avvisi' ? 'Modalità PROVA: le fatture non arrivano allo SDI'), format('niente avviso prova: %s', s);
    assert exists (select 1 from jsonb_array_elements_text(s -> 'avvisi') a where a like 'Il token Openapi scade il %'),
           format('scadenza vicina: %s', s);
end $$;
select salva_configurazione_sdi(jsonb_build_object('token', 'altrotokendiproduzione0123456789ABCD',
    'ambiente', 'produzione', 'scadenza', (now() - interval '1 day')::text));
do $$ begin
    assert stato_sdi() -> 'avvisi' ? 'Il token Openapi è SCADUTO: ricollegare l''account', 'scaduto';
end $$;
reset role;

set role service_role;
do $$ begin
    assert sdi_configurazione() ->> 'url' = 'https://invoice.openapi.com', 'url produzione';
    perform sdi_registra_ciclo(true, '', 'https://invoice.openapi.com', 'gestione');
end $$;
reset role;

-- Connettore fermo da tempo
update connettore_sdi set ultimo_ciclo = now() - interval '2 hours';
set role authenticated;
select test.come('00000000-0000-0000-0030-0000000000a2');
do $$ begin
    assert exists (select 1 from jsonb_array_elements_text(stato_sdi() -> 'avvisi') a
                    where a like 'Il connettore SDI non risponde da %'), format('fermo: %s', stato_sdi());
end $$;

-- Scollegato: torna "non collegato"; con il token di server.env il connettore non lo segnala
select test.come('00000000-0000-0000-0030-0000000000a1');
do $$ begin
    assert not (rimuovi_configurazione_sdi() ->> 'collegato')::boolean, 'rimossa';
end $$;
reset role;
set role service_role;
do $$ begin
    assert sdi_configurazione() is null, 'nessuna configurazione';
    perform sdi_registra_ciclo(true, '', 'https://invoice.openapi.com', 'server');
end $$;
reset role;
set role authenticated;
select test.come('00000000-0000-0000-0030-0000000000a1');
do $$ begin
    assert not (stato_sdi() -> 'avvisi' ? 'Fatture elettroniche non collegate: collegare Aruba oppure Openapi'),
           format('token sul server: %s', stato_sdi());
end $$;
reset role;

delete from connettore_sdi;

\echo 'test_configurazione_sdi: superati'
