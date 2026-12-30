-- =============================================================================
-- Un utente è nome, PIN e ruolo: niente password, email o codici da ricordare. Lo stesso nome e
-- PIN valgono in gestione, in cassa e sul palmare. Utenti e casse si possono eliminare.
--
-- Utenti (solo amministratore):
--   crea_utente(p)              p = { nome, pin, ruolo } → id. L'account di auth.users ha un
--                               indirizzo interno, mai mostrato.
--   modifica_utente(p)          p = { id, nome?, ruolo?, attivo? }
--   elimina_utente(id)          via da elenchi, casse e accesso; vendite e documenti già fatti
--                               restano col suo nome. Non sé stessi, non l'ultimo amministratore.
-- Casse (solo amministratore):
--   collega_cassa(p)            p = { codice, descrizione?, sostituisci? } → { email, password }.
--                               La chiama la prima installazione della cassa, dopo nome e PIN di un
--                               amministratore: la password è casuale, la usa subito il programma e
--                               non la vede nessuno. Cassa già collegata: errore MDRC1, a meno di
--                               sostituisci (PC cambiato): quello vecchio non entra più.
--   elimina_cassa(codice)       le vendite già fatte restano; il suo PC non si collega più.
--   casse_con_account()         ora con "collegata" al posto dell'email.
-- Tolte: crea_cassa, password_cassa, cambia_password, email_operatori.
-- =============================================================================

alter table operatori add column eliminato boolean not null default false;
alter table terminali add column eliminata boolean not null default false;
comment on column operatori.eliminato is 'Eliminato dalla gestione: resta la riga per le vendite già fatte';
comment on column terminali.eliminata is 'Eliminata dalla gestione: resta la riga per le vendite già fatte';

drop function crea_cassa(jsonb);
drop function password_cassa(text, text);
drop function casse_con_account();
drop function cambia_password(uuid, text);
drop function email_operatori();

-- Il nome è quello con cui si entra: uno solo per negozio, senza badare a maiuscole e spazi.
-- Vale anche per i vecchi nomi utente ("mario" di mario@negozio.lan), che continuano a entrare.
create function controlla_nome_utente(p_nome text, p_escluso uuid default null) returns text
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare
    v_nome text := regexp_replace(trim(coalesce(p_nome, '')), '\s+', ' ', 'g');
begin
    if v_nome = '' then
        raise exception 'Nome mancante';
    end if;
    if position('@' in v_nome) > 0 then
        raise exception 'Nome non valido: basta il nome, es. Mario';
    end if;
    if exists (select 1 from operatori o left join auth.users u on u.id = o.id
                where not o.eliminato and o.id is distinct from p_escluso
                  and (lower(trim(o.nome)) = lower(v_nome) or lower(u.email) = lower(v_nome) || '@negozio.lan')) then
        raise exception 'Esiste già un utente che si chiama «%»: aggiungere il cognome', v_nome;
    end if;
    return v_nome;
end $$;

create or replace function crea_utente(p jsonb) returns uuid
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_id    uuid := gen_random_uuid();
    v_email text := v_id::text || '@negozio.lan';
    v_nome  text;
    v_ruolo ruolo_operatore;
begin
    perform richiedi_ruolo('amministratore');
    v_nome := controlla_nome_utente(p ->> 'nome');
    if nullif(p ->> 'ruolo', '') is null then
        raise exception 'Ruolo mancante';
    end if;
    begin
        v_ruolo := (p ->> 'ruolo')::ruolo_operatore;
    exception when invalid_text_representation then
        raise exception 'Ruolo non valido: %', p ->> 'ruolo';
    end;

    insert into auth.users (instance_id, id, aud, role, email, encrypted_password, email_confirmed_at,
                            confirmation_token, recovery_token, email_change_token_new, email_change,
                            raw_app_meta_data, raw_user_meta_data, created_at, updated_at)
    values ('00000000-0000-0000-0000-000000000000', v_id, 'authenticated', 'authenticated', v_email,
            '', now(), '', '', '', '',
            '{"provider": "email", "providers": ["email"]}', jsonb_build_object('nome', v_nome), now(), now());
    insert into auth.identities (provider_id, user_id, identity_data, provider, last_sign_in_at, created_at, updated_at)
    values (v_id::text, v_id,
            jsonb_build_object('sub', v_id::text, 'email', v_email, 'email_verified', true, 'phone_verified', false),
            'email', now(), now(), now());
    insert into operatori (id, nome, ruolo) values (v_id, v_nome, v_ruolo);
    perform imposta_pin(v_id, p ->> 'pin');   -- controlla anche le 4-8 cifre
    return v_id;
end $$;

-- Almeno un amministratore deve restare: altrimenti nessuno potrebbe più creare utenti.
-- Il lock fa passare uno alla volta due amministratori che si tolgono a vicenda.
create function richiedi_altro_amministratore(p_id uuid) returns void
language plpgsql security definer set search_path = public, pg_temp as $$
begin
    perform pg_advisory_xact_lock(hashtext('mdr:amministratori'));
    if exists (select 1 from operatori where id = p_id and ruolo = 'amministratore' and attivo and not eliminato)
       and not exists (select 1 from operatori where id <> p_id and ruolo = 'amministratore' and attivo and not eliminato) then
        raise exception 'È l''unico amministratore: prima dare questo ruolo a un altro utente';
    end if;
end $$;

create function modifica_utente(p jsonb) returns void
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_id    uuid := (p ->> 'id')::uuid;
    v_ruolo ruolo_operatore;
    o       operatori;
begin
    perform richiedi_ruolo('amministratore');
    select * into o from operatori where id = v_id and not eliminato for update;
    if not found then
        raise exception 'Utente inesistente';
    end if;
    begin
        v_ruolo := coalesce(nullif(p ->> 'ruolo', '')::ruolo_operatore, o.ruolo);
    exception when invalid_text_representation then
        raise exception 'Ruolo non valido: %', p ->> 'ruolo';
    end;
    if v_ruolo <> 'amministratore' or not coalesce((p ->> 'attivo')::boolean, o.attivo) then
        perform richiedi_altro_amministratore(v_id);
    end if;
    update operatori
       set nome = case when p ? 'nome' then controlla_nome_utente(p ->> 'nome', v_id) else o.nome end,
           ruolo = v_ruolo,
           attivo = coalesce((p ->> 'attivo')::boolean, o.attivo)
     where id = v_id;
end $$;

create function elimina_utente(p_id uuid) returns void
language plpgsql security definer set search_path = public, pg_temp as $$
begin
    perform richiedi_ruolo('amministratore');
    if p_id = auth.uid() then
        raise exception 'Non si può eliminare l''utente con cui si è entrati';
    end if;
    if not exists (select 1 from operatori where id = p_id and not eliminato) then
        raise exception 'Utente inesistente';
    end if;
    perform richiedi_altro_amministratore(p_id);
    -- attivo = false arriva anche alle casse, che lavorano sulla loro copia degli operatori
    update operatori set attivo = false, eliminato = true, codice = null where id = p_id;
    delete from operatori_pin where operatore_id = p_id;
    -- Indirizzo interno: il vecchio nome utente torna libero
    update auth.users set encrypted_password = '', email = 'eliminato-' || p_id::text || '@negozio.lan', updated_at = now()
     where id = p_id;
end $$;

create function collega_cassa(p jsonb) returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_codice text := upper(trim(coalesce(p ->> 'codice', '')));
    v_descr  text := trim(coalesce(p ->> 'descrizione', ''));
    v_id     uuid := gen_random_uuid();
    v_email  text;
    v_pw     text := encode(extensions.gen_random_bytes(24), 'hex');
    v_prima  uuid;
begin
    perform richiedi_ruolo('amministratore');
    -- Come la prima installazione della cassa (PrimaInstallazione::controllaCassa)
    if v_codice !~ '^[A-Z0-9_-]{1,20}$' then
        raise exception 'Codice della cassa non valido: «%» (lettere, numeri, - e _; es. CASSA2)', v_codice;
    end if;
    if v_codice = 'SYSTEMAPP' then
        raise exception 'SYSTEMAPP è lo storico delle vendite: scegliere un altro codice';
    end if;
    perform pg_advisory_xact_lock(hashtext('mdr:cassa:' || v_codice));
    select utente_id into v_prima from terminali where id = v_codice;
    if v_prima is not null then
        if not coalesce((p ->> 'sostituisci')::boolean, false) then
            raise exception 'La cassa % è già collegata a un PC', v_codice using errcode = 'MDRC1';
        end if;
        delete from auth.users where id = v_prima;   -- e con lui le sessioni del PC di prima
    end if;

    v_email := lower(v_codice) || '@negozio.lan';
    if exists (select 1 from auth.users where lower(email) = v_email) then   -- un vecchio utente con quel nome
        v_email := lower(v_codice) || '-' || v_id::text || '@negozio.lan';
    end if;
    -- L'account è del PC, non di una persona: nessun operatore
    insert into auth.users (instance_id, id, aud, role, email, encrypted_password, email_confirmed_at,
                            confirmation_token, recovery_token, email_change_token_new, email_change,
                            raw_app_meta_data, raw_user_meta_data, created_at, updated_at)
    values ('00000000-0000-0000-0000-000000000000', v_id, 'authenticated', 'authenticated', v_email,
            extensions.crypt(v_pw, extensions.gen_salt('bf')), now(), '', '', '', '',
            '{"provider": "email", "providers": ["email"]}', jsonb_build_object('nome', v_codice), now(), now());
    insert into auth.identities (provider_id, user_id, identity_data, provider, last_sign_in_at, created_at, updated_at)
    values (v_id::text, v_id,
            jsonb_build_object('sub', v_id::text, 'email', v_email, 'email_verified', true, 'phone_verified', false),
            'email', now(), now(), now());
    insert into terminali (id, descrizione, utente_id, attivo)
    values (v_codice, v_descr, v_id, true)
    on conflict (id) do update
        set utente_id = excluded.utente_id, attivo = true, eliminata = false,
            descrizione = case when excluded.descrizione <> '' then excluded.descrizione else terminali.descrizione end;
    return jsonb_build_object('email', v_email, 'password', v_pw);
end $$;

create function elimina_cassa(p_codice text) returns void
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_codice text := upper(trim(coalesce(p_codice, '')));
    t        terminali;
begin
    perform richiedi_ruolo('amministratore');
    if v_codice = 'SYSTEMAPP' then
        raise exception 'SYSTEMAPP è lo storico delle vendite: non si elimina';
    end if;
    select * into t from terminali where id = v_codice and not eliminata for update;
    if not found then
        raise exception 'La cassa % non esiste', v_codice;
    end if;
    if t.utente_id is not null then
        delete from auth.users where id = t.utente_id;
    end if;
    begin
        delete from terminali where id = v_codice;
    exception when foreign_key_violation then   -- ha già venduto: resta per lo storico
        update terminali set attivo = false, eliminata = true, utente_id = null where id = v_codice;
    end;
end $$;

create function casse_con_account() returns table (id text, descrizione text, collegata boolean, attivo boolean,
                                                   ultimo_contatto timestamptz)
language sql stable security definer set search_path = public, pg_temp as $$
    select t.id, t.descrizione, t.utente_id is not null, t.attivo, t.ultimo_contatto
      from terminali t
     where (select ha_ruolo('amministratore')) and not t.eliminata and t.id <> 'SYSTEMAPP'
     order by t.id
$$;

revoke all on function controlla_nome_utente(text, uuid), richiedi_altro_amministratore(uuid) from public, anon, authenticated;
revoke all on function modifica_utente(jsonb), elimina_utente(uuid), collega_cassa(jsonb), elimina_cassa(text), casse_con_account()
    from public, anon;
grant execute on function modifica_utente(jsonb), elimina_utente(uuid), collega_cassa(jsonb), elimina_cassa(text), casse_con_account()
    to authenticated;
