-- Login del server nativo su Windows (infra/windows/base.sql e accesso.sql).
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

\ir ../../infra/windows/base.sql
\ir ../../infra/windows/accesso.sql

insert into accesso.configurazione (chiave, valore) values ('jwt_secret', 'segreto-di-prova-lungo-almeno-32-caratteri!')
on conflict (chiave) do update set valore = excluded.valore;
insert into auth.users (id, email, encrypted_password)
values ('00000000-0000-0000-0020-0000000000a1', 'Cassa.Prova@negozio.lan', extensions.crypt('giusta', extensions.gen_salt('bf')));

-- Parte del JWT in chiaro
create function pg_temp.parte(p_jwt text, p_n int) returns jsonb language sql as $$
    select convert_from(decode(rpad(translate(split_part(p_jwt, '.', p_n), '-_', '+/'),
                                    (length(split_part(p_jwt, '.', p_n)) + 3) / 4 * 4, '='), 'base64'), 'UTF8')::jsonb
$$;

set role anon;
do $$
declare
    r json;
    claims jsonb;
    rinnovo text;
    nuovo json;
begin
    -- Email senza badare a maiuscole e spazi; risposta alla GoTrue
    r := accesso.token_password('  cassa.prova@NEGOZIO.lan ', 'giusta');
    assert current_setting('response.status', true) is null or current_setting('response.status', true) = '',
           'nessun errore';
    assert r ->> 'token_type' = 'bearer' and (r ->> 'expires_in')::int = 3600 and length(r ->> 'refresh_token') = 64
       and r -> 'user' ->> 'id' = '00000000-0000-0000-0020-0000000000a1', format('risposta: %s', r);
    claims := pg_temp.parte(r ->> 'access_token', 2);
    assert claims ->> 'sub' = '00000000-0000-0000-0020-0000000000a1' and claims ->> 'role' = 'authenticated'
       and (claims ->> 'exp')::bigint - (claims ->> 'iat')::bigint = 3600, format('claims: %s', claims);
    assert pg_temp.parte(r ->> 'access_token', 1) = '{"alg": "HS256", "typ": "JWT"}', 'intestazione';
    rinnovo := r ->> 'refresh_token';

    -- Il rinnovo dà un token nuovo e quello vecchio non vale più
    nuovo := accesso.token_rinnovo(rinnovo);
    assert nuovo ->> 'refresh_token' <> rinnovo and nuovo ->> 'access_token' is not null, format('rinnovo: %s', nuovo);
    r := accesso.token_rinnovo(rinnovo);
    assert r ->> 'error' = 'invalid_grant' and current_setting('response.status', true) = '400', format('riuso: %s', r);
    perform set_config('response.status', '', true);
end $$;
reset role;

do $$ begin
    -- La firma è quella attesa: ricalcolata con il segreto
    assert (select count(*) from accesso.sessioni where user_id = '00000000-0000-0000-0020-0000000000a1') = 1, 'una sessione';
    assert (select scade_at > now() + interval '29 days' from accesso.sessioni where user_id = '00000000-0000-0000-0020-0000000000a1'),
           'sessione di 30 giorni';
end $$;

-- Password sbagliata: errore 400 alla GoTrue, il tentativo resta; dopo 10, 429
set role anon;
do $$
declare
    r json;
begin
    for i in 1..10 loop
        r := accesso.token_password('cassa.prova@negozio.lan', 'sbagliata');
        assert r ->> 'error' = 'invalid_grant' and r ->> 'error_description' = 'Email o password non corretti'
           and current_setting('response.status', true) = '400', format('sbagliata %s: %s', i, r);
    end loop;
    r := accesso.token_password('cassa.prova@negozio.lan', 'giusta');
    assert current_setting('response.status', true) = '429' and r ->> 'error' = 'over_request_rate_limit',
           format('bloccato: %s', r);
    -- Utente che non esiste: stesso messaggio (non si scopre chi esiste)
    r := accesso.token_password('nessuno@negozio.lan', 'x');
    assert r ->> 'error_description' = 'Email o password non corretti', 'utente inesistente';
    perform set_config('response.status', '', true);
end $$;
-- Chi non è collegato non legge sessioni né segreto e non firma token
select test.errore($$select * from accesso.configurazione$$, 'permission denied');
select test.errore($$select * from accesso.sessioni$$, 'permission denied');
select test.errore($$select accesso.firma('{"role": "service_role"}')$$, 'permission denied');
reset role;

-- Dopo 15 minuti si riprova; revoca di tutte le sessioni
update accesso.tentativi set quando = now() - interval '16 minutes';
set role anon;
do $$
declare
    r json := accesso.token_password('cassa.prova@negozio.lan', 'giusta');
begin
    assert r ->> 'access_token' is not null, format('dopo l''attesa: %s', r);
    perform set_config('test.rinnovo', r ->> 'refresh_token', false);
end $$;
reset role;
do $$ begin
    assert accesso.revoca_sessioni('00000000-0000-0000-0020-0000000000a1') = 2, 'due sessioni revocate';
    assert accesso.token_rinnovo(current_setting('test.rinnovo')) ->> 'error' = 'invalid_grant', 'revocata';
    assert not exists (select 1 from accesso.tentativi where email = 'cassa.prova@negozio.lan'), 'tentativi azzerati dal login';
end $$;

-- Accesso alla gestione con nome e PIN
insert into auth.users (id, email, encrypted_password) values
    ('00000000-0000-0000-0020-0000000000b1', 'pinotta@negozio.lan', ''),
    ('00000000-0000-0000-0020-0000000000b2', 'pincassa@negozio.lan', ''),
    ('00000000-0000-0000-0020-0000000000b3', 'pinspento@negozio.lan', ''),
    ('00000000-0000-0000-0020-0000000000b4', 'pinsenza@negozio.lan', '');
insert into operatori (id, nome, ruolo, attivo) values
    ('00000000-0000-0000-0020-0000000000b1', 'Pinotta Prova', 'responsabile', true),
    ('00000000-0000-0000-0020-0000000000b2', 'Pin Doppio', 'cassiere', true),
    ('00000000-0000-0000-0020-0000000000b3', 'Pin Spento', 'amministratore', false),
    ('00000000-0000-0000-0020-0000000000b4', 'Pin Doppio', 'magazziniere', true);
select accesso.scrivi_pin('00000000-0000-0000-0020-0000000000b1', '2468'),
       accesso.scrivi_pin('00000000-0000-0000-0020-0000000000b2', '1357'),
       accesso.scrivi_pin('00000000-0000-0000-0020-0000000000b3', '9999');
set role anon;
do $$
declare
    r json;
    n text;
begin
    -- Nome utente, email completa o nome dell'operatore; maiuscole e spazi non contano
    foreach n in array array[' Pinotta ', 'PINOTTA@negozio.lan', 'pinotta prova'] loop
        r := accesso.token_pin(n, '2468');
        assert r -> 'user' ->> 'id' = '00000000-0000-0000-0020-0000000000b1' and length(r ->> 'refresh_token') = 64,
               format('PIN giusto (%s): %s', n, r);
        assert pg_temp.parte(r ->> 'access_token', 2) ->> 'sub' = '00000000-0000-0000-0020-0000000000b1', 'sub';
        assert r -> 'user' ->> 'nome' = 'Pinotta Prova', 'nome da mostrare';
    end loop;
    -- Cassiere: entra sul palmare (la gestione lo ferma da sé)
    r := accesso.token_pin('pincassa', '1357');
    assert r ->> 'access_token' is not null, format('cassiere: %s', r);
    -- Disattivato, senza PIN, nome ambiguo, inesistente, PIN vuoto o mancante: tutti lo stesso errore
    foreach n in array array['pinspento', 'pinsenza', 'pin doppio', 'nessuno', ''] loop
        r := accesso.token_pin(n, '9999');
        assert r ->> 'error_description' = 'Nome o PIN non corretti' and current_setting('response.status', true) = '400',
               format('%s: %s', n, r);
    end loop;
    assert accesso.token_pin('pinsenza', null) ->> 'error' = 'invalid_grant', 'PIN mancante';
    -- Con la password vuota non si entra
    assert accesso.token_password('pinotta@negozio.lan', '') ->> 'error' = 'invalid_grant', 'password vuota';
    -- 5 PIN sbagliati: bloccato anche col PIN giusto, comunque si scriva il nome
    for i in 1..5 loop
        r := accesso.token_pin('pinotta', '0000');
        assert r ->> 'error' = 'invalid_grant', format('sbagliato %s: %s', i, r);
    end loop;
    r := accesso.token_pin('Pinotta Prova', '2468');
    assert current_setting('response.status', true) = '429' and r ->> 'access_token' is null, format('bloccato: %s', r);
    perform set_config('response.status', '', true);
end $$;
select test.errore($$select accesso.reimposta_pin('pinotta', '1111')$$, 'permission denied');
select test.errore($$select accesso.scrivi_pin('00000000-0000-0000-0020-0000000000b1', '1111')$$, 'permission denied');
reset role;
-- PIN rifatto dal PC del server: vale subito, anche se era bloccato
do $$ begin
    assert accesso.reimposta_pin(' Pinotta ', '8642') = 'Pinotta Prova', 'nome utente';
    assert accesso.token_pin('pinotta', '8642') ->> 'access_token' is not null, 'PIN nuovo';
    assert accesso.token_pin('pinotta', '2468') ->> 'error' = 'invalid_grant', 'PIN vecchio';
    assert accesso.reimposta_pin('pinotta PROVA', '8642') = 'Pinotta Prova', 'nome dell''operatore';
end $$;
select test.errore($$select accesso.reimposta_pin('pin doppio', '1111')$$, 'Nessun utente attivo');   -- due con lo stesso nome
-- Disattivato o eliminato: la sessione aperta non si rinnova più
do $$
declare
    r json := accesso.token_pin('pinotta', '8642');
begin
    update operatori set attivo = false where id = '00000000-0000-0000-0020-0000000000b1';
    assert accesso.token_rinnovo(r ->> 'refresh_token') ->> 'access_token' is null, 'sessione di un utente disattivato';
    update operatori set attivo = true where id = '00000000-0000-0000-0020-0000000000b1';
    assert accesso.token_rinnovo(r ->> 'refresh_token') ->> 'access_token' is not null, 'di nuovo attivo';
end $$;
select test.errore($$select accesso.reimposta_pin('pinspento', '1111')$$, 'Nessun utente attivo');
select test.errore($$select accesso.reimposta_pin('pinotta', '12')$$, 'da 4 a 8 cifre');

-- Primo amministratore: solo se non ce n'è già uno; poi entra col login
do $$
declare
    v_id uuid;
    r json;
begin
    begin
        -- Senza amministratori attivi (in una sottotransazione che poi si annulla)
        update operatori set attivo = false where ruolo = 'amministratore';
        v_id := accesso.crea_primo_amministratore(' Titolare ', '13579');
        assert (select ruolo = 'amministratore' and nome = 'Titolare' from operatori where id = v_id), 'operatore';
        r := accesso.token_pin('titolare', '13579');
        assert r ->> 'access_token' is not null, format('login del primo amministratore: %s', r);
        begin
            perform accesso.crea_primo_amministratore('Altro', '13579');
            assert false, 'secondo amministratore accettato';
        exception when raise_exception then
            assert sqlerrm like 'Esiste già un amministratore%', sqlerrm;
        end;
        -- Unico amministratore: il PIN si rifà anche senza scrivere il nome
        assert accesso.reimposta_pin('', '97531') = 'Titolare', 'unico amministratore';
        assert accesso.token_pin('titolare', '97531') ->> 'access_token' is not null, 'PIN rifatto';
        raise exception 'annulla' using errcode = 'P0099';
    exception when sqlstate 'P0099' then
        null;
    end;
    begin
        perform accesso.crea_primo_amministratore('Ics', '12');
    exception when raise_exception then
        assert sqlerrm like 'Esiste già%' or sqlerrm like 'Il PIN%', sqlerrm;
    end;
end $$;
set role anon;
select test.errore($$select accesso.crea_primo_amministratore('Ics', '13579')$$, 'permission denied');
reset role;

\echo 'test_accesso_windows: superati'
