-- =============================================================================
-- Fatture elettroniche configurate dalla gestione, senza terminale sul server.
--
-- L'amministratore collega l'account Openapi dalla scheda Fatture: la gestione crea un token
-- con i soli permessi per le fatture (l'APIKey dell'account non passa mai dal server) e lo
-- salva qui. Il connettore SDI lo legge a ogni ciclo con sdi_configurazione() e scrive com'è
-- andata con sdi_registra_ciclo(): la gestione lo mostra con stato_sdi().
--
-- Il token non è leggibile dai client: nessuna policy, solo funzioni security definer, e
-- stato_sdi() ne restituisce solo le ultime 4 lettere.
-- Il vecchio token in config\server.env (installa_server.ps1 -Sdi) resta valido finché qui non
-- ce n'è uno.
-- =============================================================================

create table configurazione_sdi (
    id            boolean primary key default true check (id),   -- riga unica
    token         text not null check (length(token) between 20 and 4000 and token !~ '\s'),
    ambiente      text not null check (ambiente in ('prova', 'produzione')),
    scadenza      timestamptz,                -- del token, se nota (expireAt di Openapi)
    account       text,                       -- email dell'account Openapi, solo da mostrare
    aggiornata_at timestamptz not null default now(),
    aggiornata_da uuid
);
alter table configurazione_sdi enable row level security;   -- nessuna policy: solo dalle funzioni
revoke all on configurazione_sdi from anon, authenticated, public;

create table connettore_sdi (
    id            boolean primary key default true check (id),   -- riga unica
    ultimo_ciclo  timestamptz not null,
    esito         boolean not null,
    messaggio     text not null default '',
    url           text not null default '',
    fonte         text not null default ''    -- 'gestione', 'server' (server.env) o 'nessuna'
);
alter table connettore_sdi enable row level security;
revoke all on connettore_sdi from anon, authenticated, public;

comment on table configurazione_sdi is 'Token Openapi salvato dalla gestione (salva_configurazione_sdi)';
comment on table connettore_sdi is 'Ultimo ciclo del connettore SDI (sdi_registra_ciclo)';

create function url_openapi(p_ambiente text) returns text
language sql immutable set search_path = public, pg_temp as $$
    select case p_ambiente when 'produzione' then 'https://invoice.openapi.com'
                           else 'https://test.invoice.openapi.com' end;
$$;

-- Gestione (solo amministratore): salva token e ambiente.
-- p: {"token": "...", "ambiente": "prova"|"produzione", "scadenza": "2027-12-17T10:00:00Z", "account": "email"}
create function salva_configurazione_sdi(p jsonb) returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_token    text := btrim(coalesce(p ->> 'token', ''));
    v_ambiente text := coalesce(nullif(p ->> 'ambiente', ''), 'prova');
    v_scadenza timestamptz;
begin
    perform richiedi_ruolo('amministratore');
    if v_ambiente not in ('prova', 'produzione') then
        raise exception 'Ambiente non valido: %', v_ambiente using errcode = '22023';
    end if;
    if length(v_token) < 20 or v_token ~ '\s' then
        raise exception 'Token Openapi non valido: copiarlo intero, senza spazi' using errcode = '22023';
    end if;
    begin
        v_scadenza := nullif(p ->> 'scadenza', '')::timestamptz;
    exception when others then
        raise exception 'Scadenza del token non valida: %', p ->> 'scadenza' using errcode = '22023';
    end;
    insert into configurazione_sdi (token, ambiente, scadenza, account, aggiornata_at, aggiornata_da)
    values (v_token, v_ambiente, v_scadenza, nullif(btrim(coalesce(p ->> 'account', '')), ''), now(), auth.uid())
    on conflict (id) do update set token = excluded.token, ambiente = excluded.ambiente,
        scadenza = excluded.scadenza, account = excluded.account,
        aggiornata_at = excluded.aggiornata_at, aggiornata_da = excluded.aggiornata_da;
    return stato_sdi();
end $$;

-- Gestione (solo amministratore): scollega l'account. Il connettore torna al token di
-- server.env, se c'è, altrimenti si ferma.
create function rimuovi_configurazione_sdi() returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
begin
    perform richiedi_ruolo('amministratore');
    delete from configurazione_sdi;
    return stato_sdi();
end $$;

-- Gestione (amministratore e responsabile): com'è messo il collegamento con lo SDI.
create function stato_sdi() returns jsonb
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare
    c       configurazione_sdi;
    k       connettore_sdi;
    v_chi   text;
    v_ferme bigint;
    v_vecchia timestamptz;
    v_avvisi text[] := '{}';
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    select * into c from configurazione_sdi;
    select * into k from connettore_sdi;
    select o.nome into v_chi from operatori o where o.id = c.aggiornata_da;
    select count(*), min(created_at) into v_ferme, v_vecchia
      from fatture_sdi where stato in ('da_inviare', 'invio_in_corso');

    if c.id is null and coalesce(k.fonte, '') <> 'server' then
        v_avvisi := v_avvisi || 'Fatture elettroniche non collegate: collegare l''account Openapi'::text;
    end if;
    if c.ambiente = 'prova' then
        v_avvisi := v_avvisi || 'Modalità PROVA: le fatture non arrivano allo SDI'::text;
    end if;
    if c.scadenza is not null and c.scadenza < now() then
        v_avvisi := v_avvisi || 'Il token Openapi è SCADUTO: ricollegare l''account'::text;
    elsif c.scadenza is not null and c.scadenza < now() + interval '30 days' then
        v_avvisi := v_avvisi || format('Il token Openapi scade il %s: ricollegare l''account prima di allora',
                                       to_char(c.scadenza at time zone 'Europe/Rome', 'DD/MM/YYYY'));
    end if;
    if c.id is not null or k.fonte = 'server' then
        if k.id is null then
            v_avvisi := v_avvisi || 'Il connettore SDI non ha ancora risposto: controllare che il server sia acceso'::text;
        elsif k.ultimo_ciclo < now() - interval '15 minutes' then
            v_avvisi := v_avvisi || format('Il connettore SDI non risponde da %s: controllare che il server sia acceso',
                                           justify_interval(date_trunc('minute', now() - k.ultimo_ciclo)));
        elsif not k.esito then
            v_avvisi := v_avvisi || ('Connettore SDI: ' || k.messaggio);
        end if;
    end if;
    if v_vecchia is not null and v_vecchia < now() - interval '2 hours' then
        v_avvisi := v_avvisi || format('%s fatture in attesa di invio, la più vecchia da %s',
                                       v_ferme, justify_interval(date_trunc('minute', now() - v_vecchia)));
    end if;

    return jsonb_build_object(
        'ora_server', now(),
        'collegato', c.id is not null,
        'ambiente', c.ambiente,
        'token', case when c.id is null then null else '…' || right(c.token, 4) end,
        'scadenza', c.scadenza,
        'account', c.account,
        'aggiornata_at', c.aggiornata_at,
        'aggiornata_da', v_chi,
        'partita_iva', (select partita_iva from impostazioni),
        'connettore', case when k.id is null then null else jsonb_build_object(
            'ultimo_ciclo', k.ultimo_ciclo, 'esito', k.esito, 'messaggio', k.messaggio,
            'url', k.url, 'fonte', k.fonte) end,
        'in_attesa', v_ferme,
        'avvisi', to_jsonb(v_avvisi));
end $$;

-- Connettore (service_role): token e indirizzo da usare. null se la gestione non ha
-- collegato nessun account (il connettore usa allora server.env, se c'è).
create function sdi_configurazione() returns jsonb
language sql stable security definer set search_path = public, pg_temp as $$
    select jsonb_build_object('token', c.token, 'ambiente', c.ambiente, 'url', url_openapi(c.ambiente),
                              'partita_iva', (select partita_iva from impostazioni))
      from configurazione_sdi c;
$$;

-- Connettore (service_role): esito dell'ultimo ciclo, per la gestione.
create function sdi_registra_ciclo(p_esito boolean, p_messaggio text, p_url text, p_fonte text)
returns void
language sql security definer set search_path = public, pg_temp as $$
    insert into connettore_sdi (ultimo_ciclo, esito, messaggio, url, fonte)
    values (now(), p_esito, left(coalesce(p_messaggio, ''), 500), coalesce(p_url, ''), coalesce(p_fonte, ''))
    on conflict (id) do update set ultimo_ciclo = excluded.ultimo_ciclo, esito = excluded.esito,
        messaggio = excluded.messaggio, url = excluded.url, fonte = excluded.fonte;
$$;

revoke all on function url_openapi(text), salva_configurazione_sdi(jsonb), rimuovi_configurazione_sdi(),
    stato_sdi(), sdi_configurazione(), sdi_registra_ciclo(boolean, text, text, text)
    from public, anon, authenticated;
grant execute on function salva_configurazione_sdi(jsonb), rimuovi_configurazione_sdi(), stato_sdi()
    to authenticated;
grant execute on function sdi_configurazione(), sdi_registra_ciclo(boolean, text, text, text)
    to service_role;
