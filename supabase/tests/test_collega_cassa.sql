-- Casse collegate dal loro PC con nome e PIN di un amministratore, e casse eliminate.
-- Migrazione 20261229120000_nome_pin_ruolo.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id, email) values ('00000000-0000-0000-0123-0000000000a1', 'capo-casse@prova.lan'),
                                          ('00000000-0000-0000-0123-0000000000b1', 'cassiera-casse@prova.lan'),
                                          ('00000000-0000-0000-0123-0000000000c1', 'cassa9@negozio.lan');
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0123-0000000000a1', 'Capo casse', 'amministratore'),
    ('00000000-0000-0000-0123-0000000000b1', 'Cassiera casse', 'cassiere');
-- Un terminale che esiste già, senza PC
insert into terminali (id, descrizione, attivo) values ('CASSA8', 'Banco frutta', false),
                                                       ('SYSTEMAPP', 'Storico', false) on conflict do nothing;

set role authenticated;
select test.come('00000000-0000-0000-0123-0000000000a1');
select collega_cassa('{"codice": " cassa7 ", "descrizione": "Cassa vicino alla porta"}') as c7 \gset
select collega_cassa('{"codice": "CASSA8"}') as c8 \gset
select collega_cassa('{"codice": "CASSA9"}') as c9 \gset
select test.errore($$select collega_cassa('{"codice": "CASSA7"}')$$, 'già collegata');
select test.errore($$select collega_cassa('{"codice": "CASSA 9"}')$$, 'Codice della cassa non valido');
select test.errore($$select collega_cassa('{"codice": "systemapp"}')$$, 'storico');
do $$ begin
    begin
        perform collega_cassa('{"codice": "CASSA7"}');
        assert false, 'doveva rifiutare';
    exception when sqlstate 'MDRC1' then null;   -- la cassa lo riconosce e chiede se sostituire il PC
    end;
    assert (select count(*) from casse_con_account() where id in ('CASSA7', 'CASSA8', 'CASSA9') and collegata) = 3, 'elenco';
    assert not exists (select 1 from casse_con_account() where id = 'SYSTEMAPP'), 'lo storico non è una cassa';
end $$;
reset role;

create function pg_temp.accesso_giusto(c jsonb) returns boolean language sql as $$
    select exists (select 1 from auth.users u where u.email = c ->> 'email'
                      and u.encrypted_password = extensions.crypt(c ->> 'password', u.encrypted_password))
$$;
create function pg_temp.vero(b boolean, cosa text) returns void language plpgsql as $$
begin assert b, cosa; end $$;
select pg_temp.vero(pg_temp.accesso_giusto(:'c7') and pg_temp.accesso_giusto(:'c8') and pg_temp.accesso_giusto(:'c9'), 'accesso del PC'),
       pg_temp.vero(:'c7'::jsonb ->> 'email' = 'cassa7@negozio.lan', 'indirizzo della cassa'),
       pg_temp.vero(:'c9'::jsonb ->> 'email' <> 'cassa9@negozio.lan', 'indirizzo di un altro utente'),
       pg_temp.vero(length(:'c7'::jsonb ->> 'password') >= 40, 'password casuale');
do $$ begin
    assert (select attivo and descrizione = 'Banco frutta' from terminali where id = 'CASSA8'), 'terminale esistente riattivato';
    assert not exists (select 1 from operatori o join terminali t on t.utente_id = o.id), 'la cassa non è un operatore';
end $$;
select utente_id as pc7 from terminali where id = 'CASSA7' \gset

set role authenticated;
select test.come(:'pc7');
do $$ begin
    assert terminale_corrente() = 'CASSA7' and ruolo_corrente() = 'cassiere', 'lavora come cassiere sul suo terminale';
end $$;

-- PC cambiato: quello di prima non entra più
select test.come('00000000-0000-0000-0123-0000000000a1');
select collega_cassa('{"codice": "CASSA7", "sostituisci": true}') as nuova7 \gset
select test.come(:'pc7');
do $$ begin
    assert ruolo_corrente() is null and terminale_corrente() is null, 'il PC vecchio è fuori';
end $$;
reset role;
select pg_temp.vero(pg_temp.accesso_giusto(:'nuova7') and not pg_temp.accesso_giusto(:'c7'), 'solo il PC nuovo'),
       pg_temp.vero((select descrizione from terminali where id = 'CASSA7') = 'Cassa vicino alla porta', 'descrizione rimasta');

-- Eliminare: senza vendite sparisce, con vendite resta solo per lo storico e si può ricollegare
insert into vendite (id, tipo, terminale_id, operatore_id, data_ora, totale)
values ('00000000-0000-0000-0123-0000000000f1', 'vendita', 'CASSA7', '00000000-0000-0000-0123-0000000000b1', now(), 100);
select utente_id as pc7 from terminali where id = 'CASSA7' \gset
set role authenticated;
select test.come('00000000-0000-0000-0123-0000000000a1');
select elimina_cassa('cassa7');
select elimina_cassa('CASSA8');
select test.errore($$select elimina_cassa('CASSA7')$$, 'non esiste');
select test.errore($$select elimina_cassa('SYSTEMAPP')$$, 'non si elimina');
do $$ begin
    assert not exists (select 1 from casse_con_account() where id in ('CASSA7', 'CASSA8')), 'via dall''elenco';
end $$;
reset role;
select pg_temp.vero(not exists (select 1 from auth.users where id = :'pc7'), 'account del PC cancellato');
do $$ begin
    assert (select eliminata and not attivo and utente_id is null from terminali where id = 'CASSA7'), 'resta per lo storico';
    assert not exists (select 1 from terminali where id = 'CASSA8'), 'mai usata: cancellata';
    assert exists (select 1 from vendite where id = '00000000-0000-0000-0123-0000000000f1'), 'la vendita resta';
end $$;
set role authenticated;
select test.come('00000000-0000-0000-0123-0000000000a1');
select collega_cassa('{"codice": "CASSA7"}');
do $$ begin
    assert (select collegata and attivo from casse_con_account() where id = 'CASSA7'), 'ricollegata dopo l''eliminazione';
end $$;

-- La cassiera non collega, non elimina e non le vede
select test.come('00000000-0000-0000-0123-0000000000b1');
select test.errore($$select collega_cassa('{"codice": "CASSA5"}')$$, 'non autorizzato');
select test.errore($$select elimina_cassa('CASSA7')$$, 'non autorizzato');
do $$ begin
    assert (select count(*) from casse_con_account()) = 0, 'la cassiera non vede le casse';
end $$;
reset role;

\echo 'test_collega_cassa: superati'
