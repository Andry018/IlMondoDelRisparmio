-- Utenti dalla gestione: nome, PIN e ruolo; modifica ed eliminazione.
-- Migrazione 20261229120000_nome_pin_ruolo.sql
\set ON_ERROR_STOP on
\set QUIET on
\o NUL

insert into auth.users (id, email) values ('00000000-0000-0000-0011-0000000000a1', 'capo-utenti@negozio.lan'),
                                          ('00000000-0000-0000-0011-0000000000b1', 'cassa@prova.lan');
insert into operatori (id, nome, ruolo) values
    ('00000000-0000-0000-0011-0000000000a1', 'Capo utenti', 'amministratore'),
    ('00000000-0000-0000-0011-0000000000b1', 'Cassa utenti', 'cassiere');

set role authenticated;
select test.come('00000000-0000-0000-0011-0000000000a1');

select crea_utente('{"nome": "  Mario   Rossi ", "pin": "4321", "ruolo": "responsabile"}') as mario \gset
select crea_utente('{"nome": "Lucia", "pin": "1234", "ruolo": "cassiere"}') as lucia \gset
select test.errore($$select crea_utente('{"nome": "mario rossi", "pin": "4321", "ruolo": "cassiere"}')$$, 'Esiste già un utente');
select test.errore($$select crea_utente('{"nome": "Capo-Utenti", "pin": "4321", "ruolo": "cassiere"}')$$, 'Esiste già un utente');
select test.errore($$select crea_utente('{"nome": " ", "pin": "4321", "ruolo": "cassiere"}')$$, 'Nome mancante');
select test.errore($$select crea_utente('{"nome": "x@y.it", "pin": "4321", "ruolo": "cassiere"}')$$, 'Nome non valido');
select test.errore($$select crea_utente('{"nome": "Kappa", "ruolo": "cassiere"}')$$, 'da 4 a 8 cifre');
select test.errore($$select crea_utente('{"nome": "Kappa", "pin": "12", "ruolo": "cassiere"}')$$, 'da 4 a 8 cifre');
select test.errore($$select crea_utente('{"nome": "Kappa", "pin": "4321"}')$$, 'Ruolo mancante');
select test.errore($$select crea_utente('{"nome": "Kappa", "pin": "4321", "ruolo": "capo"}')$$, 'Ruolo non valido');

-- Modifica: solo i campi indicati
select modifica_utente(jsonb_build_object('id', :'mario', 'nome', 'Mario R.'));
select modifica_utente(jsonb_build_object('id', :'mario', 'nome', 'mario r.', 'ruolo', 'magazziniere'));   -- il suo stesso nome va bene
select test.errore(format('select modifica_utente(%L)', jsonb_build_object('id', :'mario', 'nome', 'LUCIA')), 'Esiste già un utente');
select test.errore(format('select modifica_utente(%L)', jsonb_build_object('id', gen_random_uuid(), 'nome', 'Zeta')), 'Utente inesistente');
reset role;

do $$
declare
    o operatori;
    u record;
begin
    select * into o from operatori where nome = 'mario r.';
    assert o.ruolo = 'magazziniere' and o.attivo and not o.eliminato and o.codice is null, 'utente modificato';
    select * into u from auth.users where id = o.id;
    assert u.encrypted_password = '' and u.email = o.id::text || '@negozio.lan', 'nessuna password, indirizzo interno';
    assert u.confirmation_token = '' and u.recovery_token = '' and u.email_change = '', 'token vuoti, non NULL (GoTrue)';
    assert exists (select 1 from auth.identities where user_id = o.id), 'identità';
    assert exists (select 1 from operatori_pin p where p.operatore_id = o.id and p.hash = calcola_hash_pin(p.sale, '4321')), 'PIN';
    assert not exists (select 1 from operatori where nome = 'Kappa'), 'utente rifiutato non creato';
end $$;

-- Lucia ha venduto: eliminata, la vendita resta con il suo nome
insert into terminali (id, descrizione) values ('CASSAUT', 'Prova utenti');
insert into vendite (id, tipo, terminale_id, operatore_id, data_ora, totale)
values ('00000000-0000-0000-0011-0000000000f1', 'vendita', 'CASSAUT', :'lucia', now(), 100);
set role authenticated;
select test.come('00000000-0000-0000-0011-0000000000a1');
select elimina_utente(:'lucia');
select test.errore(format('select elimina_utente(%L)', :'lucia'), 'Utente inesistente');
select test.errore(format('select modifica_utente(%L)', jsonb_build_object('id', :'lucia', 'attivo', true)), 'Utente inesistente');
select test.errore($$select elimina_utente('00000000-0000-0000-0011-0000000000a1')$$, 'con cui si è entrati');
select crea_utente('{"nome": "Lucia", "pin": "5678", "ruolo": "cassiere"}') as lucia2 \gset
do $$ begin
    assert exists (select 1 from v_operatori_cassa where nome = 'Lucia' and not attivo and pin_hash is null),
           'le casse vengono a sapere che non lavora più';
end $$;
reset role;
do $$ begin
    assert (select o.nome from vendite v join operatori o on o.id = v.operatore_id
             where v.id = '00000000-0000-0000-0011-0000000000f1') = 'Lucia', 'storico col nome';
    assert (select count(*) from operatori where nome = 'Lucia' and not eliminato) = 1, 'nome di nuovo libero';
end $$;

-- L'ultimo amministratore non si toglie (gli altri dei test si spengono solo in questa transazione)
begin;
update operatori set attivo = false where ruolo = 'amministratore' and id <> '00000000-0000-0000-0011-0000000000a1';
set local role authenticated;
select test.come('00000000-0000-0000-0011-0000000000a1');
select test.errore($$select modifica_utente('{"id": "00000000-0000-0000-0011-0000000000a1", "ruolo": "cassiere"}')$$, 'unico amministratore');
select test.errore($$select modifica_utente('{"id": "00000000-0000-0000-0011-0000000000a1", "attivo": false}')$$, 'unico amministratore');
select modifica_utente('{"id": "00000000-0000-0000-0011-0000000000a1", "nome": "Capo rinominato"}');
rollback;

-- Il cassiere non crea, non modifica, non elimina; le funzioni interne non si chiamano da fuori
set role authenticated;
select test.come('00000000-0000-0000-0011-0000000000b1');
select test.errore($$select crea_utente('{"nome": "Vu", "pin": "4321", "ruolo": "cassiere"}')$$, 'non autorizzato');
select test.errore(format('select modifica_utente(%L)', jsonb_build_object('id', :'mario', 'nome', 'Vu')), 'non autorizzato');
select test.errore(format('select elimina_utente(%L)', :'mario'), 'non autorizzato');
select test.errore($$select controlla_nome_utente('Vu')$$, 'permission denied');
reset role;

\echo 'test_utenti: superati'
