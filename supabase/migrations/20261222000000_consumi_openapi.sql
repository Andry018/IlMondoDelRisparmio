-- =============================================================================
-- Consumi Openapi nella scheda Fatture: credito residuo e richieste comprese nel piano.
--
-- Openapi dà credito (/credit) e contatori (/counters) solo con email + APIKey dell'account,
-- non con il token delle fatture. L'amministratore la salva dalla gestione (Collega Openapi);
-- come il token non è leggibile dai client. Il connettore la usa per leggere i consumi e li
-- scrive con sdi_registra_consumi(); la gestione li mostra con consumi_sdi() e con
-- richiedi_consumi_sdi() chiede un aggiornamento al prossimo ciclo.
-- =============================================================================

alter table configurazione_sdi
    add column api_key text check (api_key is null or (length(api_key) between 10 and 500 and api_key !~ '\s')),
    add column consumi jsonb,                  -- {"credito": 18.4, "contatori": {...}} come da Openapi
    add column consumi_at timestamptz,         -- quando il connettore li ha letti
    add column consumi_errore text,            -- ultimo errore nella lettura, '' se andata bene
    add column consumi_richiesti_at timestamptz;

-- Gestione (solo amministratore): salva o toglie (null) l'APIKey dell'account collegato.
create function salva_chiave_openapi(p_api_key text) returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_chiave text := nullif(btrim(coalesce(p_api_key, '')), '');
begin
    perform richiedi_ruolo('amministratore');
    if not exists (select 1 from configurazione_sdi) then
        raise exception 'Collegare prima l''account Openapi' using errcode = '22023';
    end if;
    if v_chiave is not null and (length(v_chiave) not between 10 and 500 or v_chiave ~ '\s') then
        raise exception 'APIKey Openapi non valida: copiarla intera, senza spazi' using errcode = '22023';
    end if;
    update configurazione_sdi
       set api_key = v_chiave, consumi = null, consumi_at = null, consumi_errore = null,
           consumi_richiesti_at = now();
    return consumi_sdi();
end $$;

-- Gestione (amministratore e responsabile): ultimi consumi letti dal connettore.
create function consumi_sdi() returns jsonb
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare
    c configurazione_sdi;
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    select * into c from configurazione_sdi;
    return jsonb_build_object(
        'ora_server', now(),
        'collegato', c.id is not null,
        'ambiente', c.ambiente,
        'chiave_salvata', c.api_key is not null,
        'consumi', c.consumi,
        'consumi_at', c.consumi_at,
        'errore', nullif(c.consumi_errore, ''),
        'richiesti_at', c.consumi_richiesti_at);
end $$;

-- Gestione (amministratore e responsabile): il tasto Aggiorna. Il connettore rilegge i consumi
-- al prossimo ciclo (di solito entro un minuto).
create function richiedi_consumi_sdi() returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    update configurazione_sdi set consumi_richiesti_at = now();
    return consumi_sdi();
end $$;

-- Connettore (service_role): email e APIKey, se salvate, e se i consumi vanno riletti
-- (richiesti dalla gestione o più vecchi di 30 minuti).
create function sdi_chiave_consumi() returns jsonb
language sql stable security definer set search_path = public, pg_temp as $$
    select jsonb_build_object('account', c.account, 'api_key', c.api_key, 'ambiente', c.ambiente,
                              'da_aggiornare', c.consumi_at is null
                                  or c.consumi_at < now() - interval '30 minutes'
                                  or c.consumi_richiesti_at > c.consumi_at)
      from configurazione_sdi c
     where c.api_key is not null and c.account is not null;
$$;

-- Connettore (service_role): consumi letti (p_consumi) o errore (p_errore).
create function sdi_registra_consumi(p_consumi jsonb, p_errore text) returns void
language sql security definer set search_path = public, pg_temp as $$
    update configurazione_sdi
       set consumi = coalesce(p_consumi, consumi),
           consumi_at = now(),
           consumi_errore = left(coalesce(p_errore, ''), 500);
$$;

revoke all on function salva_chiave_openapi(text), consumi_sdi(), richiedi_consumi_sdi(),
    sdi_chiave_consumi(), sdi_registra_consumi(jsonb, text) from public, anon, authenticated;
grant execute on function salva_chiave_openapi(text), consumi_sdi(), richiedi_consumi_sdi() to authenticated;
grant execute on function sdi_chiave_consumi(), sdi_registra_consumi(jsonb, text) to service_role;
