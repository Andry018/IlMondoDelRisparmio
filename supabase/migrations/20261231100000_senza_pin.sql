-- =============================================================================
-- Si entra col solo nome, senza PIN (cassa, gestione, palmare): scelta del negozio, 31/12/2026.
-- crea_utente non chiede più il PIN; se un programma di prima lo manda ancora, si salva come prima.
-- L'accesso è accesso.token_pin (infra/windows/accesso.sql), che non lo guarda più. operatori_pin,
-- imposta_pin e verifica_pin restano per i programmi fino alla 0.9.5.
-- =============================================================================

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
    if nullif(p ->> 'pin', '') is not null then
        perform imposta_pin(v_id, p ->> 'pin');
    end if;
    return v_id;
end $$;
