-- =============================================================================
-- Fatture elettroniche con Aruba al posto di Openapi: chi usa già Aruba tiene lo stesso
-- codice destinatario (KRRH6B9). Tre modi, in configurazione_sdi.fornitore:
--
--   openapi         come prima: token salvato dalla gestione
--   aruba           il connettore entra nei web service di Aruba con nome utente e password.
--                   Aruba li apre solo alle utenze Premium, o alle base collegate con delega
--   aruba_manuale   account base: il file si salva dalla gestione e si carica a mano sul sito di
--                   Aruba (segna_fattura_aruba); le fatture dei fornitori scaricate dal sito si
--                   caricano dalla gestione (importa_fattura_passiva)
--
-- La password, come il token, non è leggibile dai client: solo sdi_configurazione (service_role).
-- Per Aruba openapi_id contiene il nome del file della fattura (IT01879020517_abcde.xml.p7m).
-- =============================================================================

alter table configurazione_sdi
    add column fornitore text not null default 'openapi' check (fornitore in ('openapi', 'aruba', 'aruba_manuale')),
    add column utente    text check (length(utente) between 1 and 200),
    add column password  text check (length(password) between 1 and 500),
    alter column token drop not null,
    add constraint configurazione_sdi_accesso check (case fornitore
        when 'openapi' then token is not null and password is null
        when 'aruba'   then token is null and utente is not null and password is not null
        else token is null and password is null end);

create function fornitore_sdi() returns text
language sql stable security definer set search_path = public, pg_temp as $$
    select coalesce((select fornitore from configurazione_sdi), 'openapi');
$$;

-- -----------------------------------------------------------------------------
-- XML: con Aruba il trasmittente deve essere Aruba PEC (errore 0094). Openapi invece lo
-- riscrive da solo: lì resta la partita IVA del negozio.
-- -----------------------------------------------------------------------------
create function xml_per_tramite(p_xml text) returns text
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare
    s         impostazioni;
    v_paese   text := 'IT';
    v_codice  text := '01879020517';
begin
    if fornitore_sdi() = 'openapi' then
        select * into s from impostazioni;
        v_paese := piva_paese(s.partita_iva, s.nazione);
        v_codice := piva_codice(s.partita_iva);
    end if;
    return regexp_replace(p_xml, '<IdTrasmittente>.*?</IdTrasmittente>',
        '<IdTrasmittente><IdPaese>' || v_paese || '</IdPaese><IdCodice>' || v_codice || '</IdCodice></IdTrasmittente>');
end $$;

-- Lo schema delle fatture ammette solo i caratteri Latin-1: euro, virgolette e trattini tipografici
-- (incollati da un listino o da Word) farebbero rifiutare la fattura. Si scrivono in modo equivalente.
create function testo_fattura(p text) returns text
language plpgsql immutable set search_path = public, pg_temp as $$
declare
    v    text := normalize(p, NFC);
    c    text;
    v_in text;
begin
    v := replace(v, '€', 'EUR');
    v := translate(v, U&'\2018\2019\201A\2032\201C\201D\201E\2033\2010\2011\2012\2013\2014\2212\2022\2009\202F',
                      '''''''''""""------·  ');
    for c in select distinct m[1] from regexp_matches(v, '([^\u0001-\u00FF])', 'g') as m loop
        -- lettere di altre lingue: senza il segno (c con la pipa -> c); quello che resta diventa ?
        v_in := regexp_replace(normalize(c, NFKD), '[\u0300-\u036F]', '', 'g');
        v_in := regexp_replace(v_in, '[^\u0020-\u007E]|[&<>]', '?', 'g');
        v := replace(v, c, v_in);
    end loop;
    return v;
end $$;

alter function fattura_xml(uuid) rename to fattura_xml_base;
create function fattura_xml(p_documento_id uuid) returns text
language sql stable security definer set search_path = public, pg_temp as $$
    select xml_per_tramite(testo_fattura(fattura_xml_base(p_documento_id)));
$$;

-- Le fatture già in coda quando si cambia tramite partono con il trasmittente giusto.
create or replace function sdi_prendi_da_inviare(p_limite int default 5)
returns table (documento_id uuid, numero text, data date, xml text)
language plpgsql security definer set search_path = public, pg_temp as $$
#variable_conflict use_column
begin
    return query
    with presi as (
        select f.documento_id
          from fatture_sdi f
         where f.stato = 'da_inviare' and coalesce(f.prossimo_tentativo_at, '-infinity') <= now()
           and fornitore_sdi() <> 'aruba_manuale'
         order by f.created_at
         limit p_limite
           for update skip locked
    )
    update fatture_sdi f
       set stato = 'invio_in_corso', tentativi = f.tentativi + 1, presa_at = now(), xml = xml_per_tramite(f.xml)
      from presi, documenti d
     where f.documento_id = presi.documento_id and d.id = f.documento_id
    returning f.documento_id, numero_documento(d.tipo, d.numero), d.data, f.xml;
end $$;

-- Dopo un cambio di tramite ognuno chiede solo le fatture passate da lui.
create or replace function sdi_in_attesa()
returns table (documento_id uuid, openapi_id text)
language sql stable security definer set search_path = public, pg_temp as $$
    select documento_id, openapi_id from fatture_sdi
     where stato = 'inviata' and openapi_id is not null
       and (openapi_id ~* '\.(xml|p7m)$') = (fornitore_sdi() <> 'openapi')
     order by inviata_at
$$;

create or replace function sdi_passive_senza_xml(p_limite int default 20)
returns table (id uuid, openapi_id text)
language sql stable security definer set search_path = public, pg_temp as $$
    select id, openapi_id from fatture_passive
     where xml is null and xml_tentativi < 5
       and (openapi_id ~* '\.(xml|p7m)$') = (fornitore_sdi() <> 'openapi')
     order by created_at
     limit p_limite
$$;

-- -----------------------------------------------------------------------------
-- Configurazione
-- p: {"token", "ambiente", "scadenza", "account"}                          Openapi, come prima
--    {"fornitore": "aruba", "utente", "password", "ambiente"}              password vuota = quella salvata
--    {"fornitore": "aruba_manuale"}
-- -----------------------------------------------------------------------------
create or replace function salva_configurazione_sdi(p jsonb) returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_fornitore text := coalesce(nullif(p ->> 'fornitore', ''), 'openapi');
    v_token     text := btrim(coalesce(p ->> 'token', ''));
    v_ambiente  text := coalesce(nullif(p ->> 'ambiente', ''), 'prova');
    v_utente    text := nullif(btrim(coalesce(p ->> 'utente', '')), '');
    v_password  text := nullif(coalesce(p ->> 'password', ''), '');
    v_scadenza  timestamptz;
    c           configurazione_sdi;
begin
    perform richiedi_ruolo('amministratore');
    if v_fornitore not in ('openapi', 'aruba', 'aruba_manuale') then
        raise exception 'Servizio per le fatture non valido: %', v_fornitore using errcode = '22023';
    end if;
    if v_ambiente not in ('prova', 'produzione') then
        raise exception 'Ambiente non valido: %', v_ambiente using errcode = '22023';
    end if;
    select * into c from configurazione_sdi for update;

    if v_fornitore = 'openapi' then
        if length(v_token) < 20 or v_token ~ '\s' then
            raise exception 'Token Openapi non valido: copiarlo intero, senza spazi' using errcode = '22023';
        end if;
        begin
            v_scadenza := nullif(p ->> 'scadenza', '')::timestamptz;
        exception when others then
            raise exception 'Scadenza del token non valida: %', p ->> 'scadenza' using errcode = '22023';
        end;
        v_utente := null;
        v_password := null;
    else
        v_token := null;
        if v_fornitore = 'aruba' then
            if v_password is null and c.fornitore = 'aruba' and c.utente = v_utente and c.ambiente = v_ambiente then
                v_password := c.password;
            end if;
            if v_utente is null or v_password is null then
                raise exception 'Scrivere nome utente e password di Aruba' using errcode = '22023';
            end if;
        else
            v_ambiente := 'produzione';
            v_utente := null;
            v_password := null;
        end if;
    end if;

    if fornitore_sdi() <> v_fornitore and exists (select 1 from fatture_sdi where stato = 'invio_in_corso') then
        raise exception 'Una fattura è in invio proprio adesso: riprovare tra una ventina di minuti'
              using errcode = '55000';
    end if;

    insert into configurazione_sdi (fornitore, token, utente, password, ambiente, scadenza, account,
                                    aggiornata_at, aggiornata_da)
    values (v_fornitore, v_token, v_utente, v_password, v_ambiente, v_scadenza,
            case when v_fornitore = 'openapi' then nullif(btrim(coalesce(p ->> 'account', '')), '') end, now(), auth.uid())
    on conflict (id) do update set fornitore = excluded.fornitore, token = excluded.token, utente = excluded.utente,
        password = excluded.password, ambiente = excluded.ambiente, scadenza = excluded.scadenza,
        account = excluded.account, aggiornata_at = excluded.aggiornata_at, aggiornata_da = excluded.aggiornata_da,
        api_key = case when excluded.fornitore = 'openapi' then configurazione_sdi.api_key end,
        consumi = case when excluded.fornitore = 'openapi' then configurazione_sdi.consumi end;
    return stato_sdi();
end $$;

-- Connettore (service_role): con che cosa entrare. null se la gestione non ha collegato niente.
create or replace function sdi_configurazione() returns jsonb
language sql stable security definer set search_path = public, pg_temp as $$
    select jsonb_build_object('fornitore', c.fornitore, 'token', c.token, 'utente', c.utente, 'password', c.password,
                              'ambiente', c.ambiente, 'aggiornata_at', c.aggiornata_at,
                              'url', case when c.fornitore = 'openapi' then url_openapi(c.ambiente) end,
                              'partita_iva', (select partita_iva from impostazioni))
      from configurazione_sdi c;
$$;

-- I consumi (credito, contatori) esistono solo con Openapi.
create or replace function consumi_sdi() returns jsonb
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare
    c configurazione_sdi;
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    select * into c from configurazione_sdi where fornitore = 'openapi';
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

create or replace function stato_sdi() returns jsonb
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
        v_avvisi := v_avvisi || 'Fatture elettroniche non collegate: collegare Aruba oppure Openapi'::text;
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
    if c.fornitore = 'aruba_manuale' then
        if v_ferme > 0 then
            v_avvisi := v_avvisi || case when v_ferme = 1 then '1 fattura da caricare sul sito di Aruba'
                                         else format('%s fatture da caricare sul sito di Aruba', v_ferme) end;
        end if;
    else
        if c.id is not null or k.fonte = 'server' then
            if k.id is null then
                v_avvisi := v_avvisi || 'Il connettore SDI non ha ancora risposto: controllare che il server sia acceso'::text;
            elsif k.ultimo_ciclo < now() - interval '15 minutes' then
                v_avvisi := v_avvisi || format('Il connettore SDI non risponde da %s: controllare che il server sia acceso',
                                               justify_interval(date_trunc('minute', now() - k.ultimo_ciclo)));
            elsif c.fornitore = 'aruba' and c.aggiornata_at > k.ultimo_ciclo then
                v_avvisi := v_avvisi || 'Collegamento salvato: il server prova ad entrare in Aruba entro un paio di minuti'::text;
            elsif not k.esito then
                v_avvisi := v_avvisi || ('Connettore SDI: ' || k.messaggio);
            end if;
        end if;
        if v_vecchia is not null and v_vecchia < now() - interval '2 hours' then
            v_avvisi := v_avvisi || format('%s fatture in attesa di invio, la più vecchia da %s',
                                           v_ferme, justify_interval(date_trunc('minute', now() - v_vecchia)));
        end if;
    end if;

    return jsonb_build_object(
        'ora_server', now(),
        'collegato', c.id is not null,
        'fornitore', c.fornitore,
        'ambiente', c.ambiente,
        'token', case when c.token is null then null else '…' || right(c.token, 4) end,
        'utente', c.utente,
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

-- -----------------------------------------------------------------------------
-- Aruba a mano: la fattura caricata sul sito e il suo esito li segna l'operatore.
--   caricata      da_inviare → inviata (o torna indietro da un esito segnato per sbaglio)
--   consegnata, scartata     da inviata
--   da_caricare   inviata → da_inviare (segnata per sbaglio)
-- Le fatture inviate dal programma (openapi_id presente) non si segnano a mano.
-- -----------------------------------------------------------------------------
create function segna_fattura_aruba(p_documento_id uuid, p_esito text, p_messaggio text default '') returns text
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    f fatture_sdi;
    v_stato text;
    v_messaggio text := nullif(left(btrim(coalesce(p_messaggio, '')), 500), '');
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    select * into f from fatture_sdi where documento_id = p_documento_id for update;
    if not found then
        raise exception 'Fattura % non presente nella coda SDI', p_documento_id;
    end if;
    if f.openapi_id is not null then
        raise exception 'Questa fattura l''ha inviata il programma: l''esito arriva da solo' using errcode = '22023';
    end if;
    v_stato := case
        when p_esito = 'caricata' and f.stato = 'da_inviare' and fornitore_sdi() = 'aruba_manuale' then 'inviata'
        when p_esito = 'caricata' and f.stato in ('consegnata', 'scartata') and f.sdi_stato = 'A MANO' then 'inviata'
        when p_esito in ('consegnata', 'scartata') and f.stato = 'inviata' then p_esito
        when p_esito = 'da_caricare' and f.stato = 'inviata' then 'da_inviare' end;
    if v_stato is null then
        raise exception 'Non si può segnare «%» una fattura nello stato «%»', p_esito, f.stato using errcode = '22023';
    end if;
    update fatture_sdi
       set stato = v_stato, sdi_stato = 'A MANO',
           -- il file salvato dalla gestione nasce al momento, coi dati di cliente e negozio di adesso
           xml = case when f.stato = 'da_inviare' then fattura_xml(p_documento_id) else f.xml end,
           inviata_at = case when v_stato = 'da_inviare' then null else coalesce(inviata_at, now()) end,
           sdi_messaggio = coalesce(v_messaggio, case v_stato when 'inviata' then 'Caricata a mano sul sito di Aruba'
                                                              when 'consegnata' then 'Consegnata (segnata a mano)' end),
           ultimo_errore = case when v_stato = 'scartata'
                                then coalesce(v_messaggio, 'Scartata: il motivo è sul sito di Aruba') end
     where documento_id = p_documento_id;
    return v_stato;
end $$;

-- -----------------------------------------------------------------------------
-- Fatture dei fornitori lette direttamente dal file: dal connettore (Aruba) e dalla gestione.
-- Una fattura si riconosce da partita IVA del fornitore, tipo, numero e data, qualunque sia la strada:
-- due copie si caricherebbero due volte in magazzino.
-- Esito: {"esito": "importata"|"gia_presente"|"scartata", "motivo", "id", "numero", "data", "righe", "fornitore"}
-- -----------------------------------------------------------------------------
create function registra_passiva_da_xml(p_xml text, p_nome_file text, p_sdi_id text, p_solo_controllo boolean default false) returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_testo text := regexp_replace(coalesce(p_xml, ''), '^\uFEFF?\s*<\?xml[^>]*\?>', '');
    v_doc   xml;
    ced     text := '/*/*[local-name()=''FatturaElettronicaHeader'']/*[local-name()=''CedentePrestatore'']/*[local-name()=''DatiAnagrafici'']';
    ces     text := '/*/*[local-name()=''FatturaElettronicaHeader'']/*[local-name()=''CessionarioCommittente'']/*[local-name()=''DatiAnagrafici'']';
    corpo   text := '/*/*[local-name()=''FatturaElettronicaBody'']';
    gen     text := '/*/*[local-name()=''FatturaElettronicaBody''][1]/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']';
    v_paese text; v_piva text; v_nome text; v_tipo text; v_numero text; v_data date;
    v_imponibile bigint; v_imposta bigint; v_totale bigint; v_n_totali int; v_n_corpi int;
    v_cliente text[];
    s       impostazioni;
    v_id    uuid;
    v_righe int;
begin
    begin
        v_doc := xmlparse(document v_testo);
    exception when others then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'file non leggibile');
    end;
    if not xpath_exists('/*[local-name()=''FatturaElettronica'']', v_doc) then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'non è una fattura (ricevuta o altro file)');
    end if;

    v_paese := storico_testo(v_doc, ced || '/*[local-name()=''IdFiscaleIVA'']/*[local-name()=''IdPaese'']');
    v_piva  := storico_testo(v_doc, ced || '/*[local-name()=''IdFiscaleIVA'']/*[local-name()=''IdCodice'']');
    v_nome  := storico_testo(v_doc, ced || '/*[local-name()=''Anagrafica'']/*[local-name()=''Denominazione'']');
    if v_nome = '' then
        v_nome := btrim(storico_testo(v_doc, ced || '/*[local-name()=''Anagrafica'']/*[local-name()=''Nome'']') || ' '
                        || storico_testo(v_doc, ced || '/*[local-name()=''Anagrafica'']/*[local-name()=''Cognome'']'));
    end if;
    v_tipo   := storico_testo(v_doc, gen || '/*[local-name()=''TipoDocumento'']');
    v_numero := storico_testo(v_doc, gen || '/*[local-name()=''Numero'']');
    begin
        v_data := left(storico_testo(v_doc, gen || '/*[local-name()=''Data'']'), 10)::date;
    exception when others then
        v_data := null;
    end;
    if v_piva = '' or v_tipo = '' or v_numero = '' or v_data is null then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'mancano fornitore, tipo, numero o data');
    end if;

    -- Solo quelle intestate al negozio (partita IVA o codice fiscale)
    select * into s from impostazioni;
    v_cliente := array[storico_testo(v_doc, ces || '/*[local-name()=''IdFiscaleIVA'']/*[local-name()=''IdCodice'']'),
                       upper(storico_testo(v_doc, ces || '/*[local-name()=''CodiceFiscale'']'))];
    if v_piva = piva_codice(s.partita_iva) then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'è una fattura emessa dal negozio', 'numero', v_numero, 'data', v_data);
    end if;
    if not coalesce(piva_codice(s.partita_iva) = any (v_cliente), false)
       and not coalesce(upper(s.codice_fiscale) = any (v_cliente), false) then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'non è intestata al negozio', 'numero', v_numero, 'data', v_data);
    end if;

    -- Il connettore e la gestione possono arrivare insieme con la stessa fattura
    perform pg_advisory_xact_lock(hashtext('mdr:passiva:' || v_piva || ':' || v_numero));
    select id into v_id from fatture_passive
     where openapi_id = p_nome_file
        or (piva_codice(fornitore_partita_iva) = piva_codice(v_piva) and numero = v_numero and data = v_data
            and coalesce(tipo_documento, v_tipo) = v_tipo)
     limit 1;
    if found then
        return jsonb_build_object('esito', 'gia_presente', 'id', v_id, 'numero', v_numero, 'data', v_data);
    end if;

    select coalesce(sum(storico_importo(x::text)), 0) into v_imponibile
      from unnest(xpath(corpo || '/*[local-name()=''DatiBeniServizi'']/*[local-name()=''DatiRiepilogo'']/*[local-name()=''ImponibileImporto'']/text()', v_doc)) x;
    select coalesce(sum(storico_importo(x::text)), 0) into v_imposta
      from unnest(xpath(corpo || '/*[local-name()=''DatiBeniServizi'']/*[local-name()=''DatiRiepilogo'']/*[local-name()=''Imposta'']/text()', v_doc)) x;
    select coalesce(sum(storico_importo(x::text)), 0), count(*) into v_totale, v_n_totali
      from unnest(xpath(corpo || '/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']/*[local-name()=''ImportoTotaleDocumento'']/text()', v_doc)) x;
    v_n_corpi := cardinality(xpath(corpo, v_doc));
    if v_n_totali <> v_n_corpi then
        v_totale := v_imponibile + v_imposta;
    end if;

    if p_solo_controllo then
        return jsonb_build_object('esito', 'nuova', 'numero', v_numero, 'data', v_data, 'fornitore', v_nome,
                                  'partita_iva', v_paese || v_piva, 'tipo_documento', v_tipo, 'totale', v_totale);
    end if;

    insert into fatture_passive (openapi_id, fornitore_id, fornitore_nome, fornitore_partita_iva, tipo_documento, numero,
                                 data, imponibile, imposta, totale, sdi_id, sdi_nome_file, risposta)
    values (p_nome_file,
            (select id from fornitori where piva_codice(partita_iva) = piva_codice(v_piva) limit 1),
            v_nome, v_paese || v_piva, v_tipo, v_numero, v_data, v_imponibile, v_imposta, v_totale,
            nullif(p_sdi_id, ''), p_nome_file, jsonb_build_object('fonte', 'aruba', 'file', p_nome_file))
    returning id into v_id;
    v_righe := sdi_registra_xml_passiva(p_nome_file, v_testo);
    return jsonb_build_object('esito', 'importata', 'id', v_id, 'numero', v_numero, 'data', v_data, 'righe', v_righe,
                              'fornitore', v_nome);
end $$;

-- Gestione: un file scaricato dal sito di Aruba. Con p_solo_controllo non registra niente: dice se
-- è una fattura "nuova" e che cosa c'è scritto, per farla vedere prima di importarla.
create function importa_fattura_passiva(p_xml text, p_nome_file text, p_solo_controllo boolean default false) returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_nome text := left(regexp_replace(btrim(coalesce(p_nome_file, '')), '^.*[/\\]', ''), 200);
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    -- "openapi_id" di Aruba finisce sempre in .xml o .p7m
    if v_nome !~* '\.(xml|p7m)$' then
        raise exception 'Nome del file non valido: %', p_nome_file using errcode = '22023';
    end if;
    -- Un nome uguale non vuol dire stessa fattura ("fattura.xml"): fuori dai nomi SDI si rende unico
    if v_nome !~* '^[A-Z]{2}[A-Z0-9]{2,28}_[A-Z0-9]{1,5}\.xml(\.p7m)?$' then
        v_nome := md5(coalesce(p_xml, '')) || '_' || v_nome;
    end if;
    return registra_passiva_da_xml(p_xml, v_nome, null, coalesce(p_solo_controllo, false));
end $$;

-- Connettore: quali di questi file mancano ancora, e registrazione di uno.
create function sdi_passive_mancanti(p_nomi jsonb) returns jsonb
language sql stable security definer set search_path = public, pg_temp as $$
    select coalesce(jsonb_agg(n order by ord), '[]') from jsonb_array_elements_text(p_nomi) with ordinality as t (n, ord)
     where not exists (select 1 from fatture_passive where openapi_id = n);
$$;

create function sdi_registra_passiva_file(p_nome_file text, p_xml text, p_sdi_id text default null) returns jsonb
language sql security definer set search_path = public, pg_temp as $$
    select registra_passiva_da_xml(p_xml, p_nome_file, p_sdi_id);
$$;

revoke all on function testo_fattura(text), fornitore_sdi(), xml_per_tramite(text), fattura_xml_base(uuid), fattura_xml(uuid),
    segna_fattura_aruba(uuid, text, text), registra_passiva_da_xml(text, text, text, boolean),
    importa_fattura_passiva(text, text, boolean), sdi_passive_mancanti(jsonb), sdi_registra_passiva_file(text, text, text)
    from public, anon, authenticated;
grant execute on function fattura_xml(uuid), segna_fattura_aruba(uuid, text, text), importa_fattura_passiva(text, text, boolean)
    to authenticated;
grant execute on function sdi_passive_mancanti(jsonb), sdi_registra_passiva_file(text, text, text) to service_role;
