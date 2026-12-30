-- =============================================================================
-- Nella gestione si entra con nome e PIN (accesso.token_pin, infra/windows/accesso.sql): la
-- password di un operatore serve solo al palmare e diventa facoltativa.
--
-- crea_utente(p): come prima, ma
--   - password facoltativa: se manca, con la password non si entra da nessuna parte (si può
--     impostare dopo con cambia_password);
--   - chi non è cassiere e non ha password deve avere il PIN, altrimenti non entrerebbe mai.
-- =============================================================================

create or replace function crea_utente(p jsonb) returns uuid
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_id     uuid := gen_random_uuid();
    v_email  text := lower(trim(coalesce(p ->> 'email', '')));
    v_pw     text := coalesce(p ->> 'password', '');
    v_nome   text := trim(coalesce(p ->> 'nome', ''));
    v_ruolo  ruolo_operatore;
    v_codice text := nullif(trim(coalesce(p ->> 'codice', '')), '');
begin
    perform richiedi_ruolo('amministratore');

    if v_email !~ '^[^@\s]+@[^@\s]+\.[^@\s]+$' then
        raise exception 'Email non valida: %', v_email;
    end if;
    begin
        v_ruolo := coalesce(nullif(p ->> 'ruolo', ''), 'amministratore')::ruolo_operatore;
    exception when invalid_text_representation then
        raise exception 'Ruolo non valido: %', p ->> 'ruolo';
    end;
    if v_pw = '' and v_ruolo <> 'cassiere' and nullif(p ->> 'pin', '') is null then
        raise exception 'Serve il PIN: con nome e PIN si entra nella gestione';
    end if;
    if v_pw <> '' and length(v_pw) < 6 then
        raise exception 'La password deve avere almeno 6 caratteri';
    end if;
    if v_nome = '' then
        raise exception 'Nome mancante';
    end if;
    if exists (select 1 from auth.users where lower(email) = v_email) then
        raise exception 'Esiste già un utente %', v_email;
    end if;
    if v_codice is not null and exists (select 1 from operatori where codice = v_codice) then
        raise exception 'Codice cassa % già usato', v_codice;
    end if;

    insert into auth.users (instance_id, id, aud, role, email, encrypted_password, email_confirmed_at,
                            confirmation_token, recovery_token, email_change_token_new, email_change,
                            raw_app_meta_data, raw_user_meta_data, created_at, updated_at)
    values ('00000000-0000-0000-0000-000000000000', v_id, 'authenticated', 'authenticated', v_email,
            case when v_pw = '' then '' else extensions.crypt(v_pw, extensions.gen_salt('bf')) end, now(), '', '', '', '',
            '{"provider": "email", "providers": ["email"]}', jsonb_build_object('nome', v_nome), now(), now());
    insert into auth.identities (provider_id, user_id, identity_data, provider, last_sign_in_at, created_at, updated_at)
    values (v_id::text, v_id,
            jsonb_build_object('sub', v_id::text, 'email', v_email, 'email_verified', true, 'phone_verified', false),
            'email', now(), now(), now());
    insert into operatori (id, nome, ruolo, codice) values (v_id, v_nome, v_ruolo, v_codice);

    if nullif(p ->> 'pin', '') is not null then
        perform imposta_pin(v_id, p ->> 'pin');
    end if;
    return v_id;
end $$;
