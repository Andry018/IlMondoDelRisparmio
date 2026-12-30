-- =============================================================================
-- Archivio delle fatture elettroniche precedenti al nuovo gestionale, solo da consultare.
--
-- Arrivano dai file FatturaPA (XML, anche estratti dai .p7m firmati) scaricati da Aruba o
-- esportati da SystemApp (strumenti/importa-systemapp/estrai_fatture.ps1): la gestione li
-- carica con importa_fattura_storica(), un file alla volta. I dati principali si leggono qui
-- dall'XML, così una fattura arrivata da due fonti si riconosce e non si duplica.
-- Non entrano nella coda SDI, nei totali né nella contabilità: sono solo da guardare e stampare.
-- =============================================================================

create table fatture_storiche (
    id              uuid primary key default gen_random_uuid(),
    direzione       text not null check (direzione in ('emessa', 'ricevuta', 'altro')),
    tipo_documento  text not null,                 -- TD01 fattura, TD04 nota di credito, ...
    numero          text not null,
    data            date not null,
    cedente_id      text not null,                 -- partita IVA (o codice fiscale) di chi emette
    cedente         text not null default '',
    cessionario_id  text not null default '',
    cessionario     text not null default '',
    imponibile      bigint not null default 0,     -- centesimi, somma dei riepiloghi IVA
    imposta         bigint not null default 0,
    totale          bigint not null default 0,
    divisa          text not null default 'EUR',
    xml             text not null,
    nome_file       text not null default '',
    fonte           text not null default '' check (fonte in ('', 'aruba', 'systemapp', 'altro')),
    importata_at    timestamptz not null default now(),
    importata_da    uuid,
    unique (cedente_id, tipo_documento, numero, data)
);
create index fatture_storiche_data on fatture_storiche (data desc);

alter table fatture_storiche enable row level security;
revoke all on fatture_storiche from anon, authenticated, public;
grant select on fatture_storiche to authenticated;
create policy lettura on fatture_storiche for select to authenticated
    using ((select ha_ruolo('amministratore', 'responsabile')));

comment on table fatture_storiche is 'Fatture elettroniche precedenti al gestionale, solo consultazione';

-- Elenco senza l'XML (che può essere grande per gli allegati).
create view v_fatture_storiche with (security_invoker = true) as
select id, direzione, tipo_documento, numero, data, cedente_id, cedente, cessionario_id, cessionario,
       case when direzione = 'ricevuta' then cedente else cessionario end as controparte,
       imponibile, imposta, totale, divisa, nome_file, fonte, importata_at
  from fatture_storiche;
revoke all on v_fatture_storiche from anon, public;
grant select on v_fatture_storiche to authenticated;

-- Testo del primo nodo che corrisponde (per nome locale, senza namespace), o ''.
create function storico_testo(p_doc xml, p_percorso text) returns text
language sql immutable set search_path = public, pg_temp as $$
    select coalesce(btrim((xpath(p_percorso || '/text()', p_doc))[1]::text), '');
$$;

-- Importo FatturaPA ("1234.50") in centesimi, metà lontano da zero.
create function storico_importo(p text) returns bigint
language sql immutable set search_path = public, pg_temp as $$
    select case when btrim(coalesce(p, '')) ~ '^-?[0-9]+(\.[0-9]+)?$' then round(btrim(p)::numeric * 100)::bigint else 0 end;
$$;

-- Carica un file FatturaPA. Esito: {"esito": "importata"|"gia_presente"|"scartata", "motivo", "id", "numero", "data"}.
-- Un file che non è una fattura (ricevute SDI, metadati) torna "scartata", senza errore.
create function importa_fattura_storica(p_xml text, p_nome_file text default '', p_fonte text default '')
returns jsonb
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_testo text;
    v_doc   xml;
    h       text := '/*[local-name()=''FatturaElettronica'']/*[local-name()=''FatturaElettronicaHeader'']';
    b       text := '/*[local-name()=''FatturaElettronica'']/*[local-name()=''FatturaElettronicaBody''][1]';
    ana     text := '/*[local-name()=''DatiAnagrafici'']';
    v_ced_id text; v_ces_id text; v_ced text; v_ces text;
    v_tipo text; v_numero text; v_data date; v_totale_doc text;
    v_imponibile bigint; v_imposta bigint;
    v_piva  text;
    v_dir   text;
    v_id    uuid;
    v_fonte text := coalesce(nullif(p_fonte, ''), '');
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    if v_fonte not in ('', 'aruba', 'systemapp', 'altro') then
        v_fonte := 'altro';
    end if;
    -- Senza BOM e dichiarazione: l'encoding l'ha già sistemato la gestione
    v_testo := regexp_replace(coalesce(p_xml, ''), '^\uFEFF?\s*<\?xml[^>]*\?>', '');
    begin
        v_doc := xmlparse(document v_testo);
    exception when others then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'XML non leggibile');
    end;
    if not xpath_exists('/*[local-name()=''FatturaElettronica'']', v_doc) then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'non è una fattura (ricevuta o altro file SDI)');
    end if;

    v_ced_id := storico_testo(v_doc, h || '/*[local-name()=''CedentePrestatore'']' || ana || '/*[local-name()=''IdFiscaleIVA'']/*[local-name()=''IdCodice'']');
    if v_ced_id = '' then
        v_ced_id := storico_testo(v_doc, h || '/*[local-name()=''CedentePrestatore'']' || ana || '/*[local-name()=''CodiceFiscale'']');
    end if;
    v_ces_id := storico_testo(v_doc, h || '/*[local-name()=''CessionarioCommittente'']' || ana || '/*[local-name()=''IdFiscaleIVA'']/*[local-name()=''IdCodice'']');
    if v_ces_id = '' then
        v_ces_id := storico_testo(v_doc, h || '/*[local-name()=''CessionarioCommittente'']' || ana || '/*[local-name()=''CodiceFiscale'']');
    end if;
    v_ced := storico_testo(v_doc, h || '/*[local-name()=''CedentePrestatore'']' || ana || '/*[local-name()=''Anagrafica'']/*[local-name()=''Denominazione'']');
    if v_ced = '' then
        v_ced := btrim(storico_testo(v_doc, h || '/*[local-name()=''CedentePrestatore'']' || ana || '/*[local-name()=''Anagrafica'']/*[local-name()=''Nome'']')
                 || ' ' || storico_testo(v_doc, h || '/*[local-name()=''CedentePrestatore'']' || ana || '/*[local-name()=''Anagrafica'']/*[local-name()=''Cognome'']'));
    end if;
    v_ces := storico_testo(v_doc, h || '/*[local-name()=''CessionarioCommittente'']' || ana || '/*[local-name()=''Anagrafica'']/*[local-name()=''Denominazione'']');
    if v_ces = '' then
        v_ces := btrim(storico_testo(v_doc, h || '/*[local-name()=''CessionarioCommittente'']' || ana || '/*[local-name()=''Anagrafica'']/*[local-name()=''Nome'']')
                 || ' ' || storico_testo(v_doc, h || '/*[local-name()=''CessionarioCommittente'']' || ana || '/*[local-name()=''Anagrafica'']/*[local-name()=''Cognome'']'));
    end if;

    v_tipo   := storico_testo(v_doc, b || '/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']/*[local-name()=''TipoDocumento'']');
    v_numero := storico_testo(v_doc, b || '/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']/*[local-name()=''Numero'']');
    begin
        v_data := storico_testo(v_doc, b || '/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']/*[local-name()=''Data'']')::date;
    exception when others then
        v_data := null;
    end;
    if v_ced_id = '' or v_tipo = '' or v_numero = '' or v_data is null then
        return jsonb_build_object('esito', 'scartata', 'motivo', 'mancano cedente, tipo, numero o data');
    end if;
    v_totale_doc := storico_testo(v_doc, b || '/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']/*[local-name()=''ImportoTotaleDocumento'']');

    select coalesce(sum(storico_importo(x::text)), 0) into v_imponibile
      from unnest(xpath(b || '/*[local-name()=''DatiBeniServizi'']/*[local-name()=''DatiRiepilogo'']/*[local-name()=''ImponibileImporto'']/text()', v_doc)) x;
    select coalesce(sum(storico_importo(x::text)), 0) into v_imposta
      from unnest(xpath(b || '/*[local-name()=''DatiBeniServizi'']/*[local-name()=''DatiRiepilogo'']/*[local-name()=''Imposta'']/text()', v_doc)) x;

    -- Emessa se il cedente è il negozio, ricevuta se il cliente è il negozio
    select regexp_replace(upper(coalesce(partita_iva, '')), '^IT', '') into v_piva from impostazioni;
    v_dir := case when v_piva <> '' and v_ced_id = v_piva then 'emessa'
                  when v_piva <> '' and v_ces_id = v_piva then 'ricevuta'
                  else 'altro' end;

    insert into fatture_storiche (direzione, tipo_documento, numero, data, cedente_id, cedente, cessionario_id,
                                  cessionario, imponibile, imposta, totale, divisa, xml, nome_file, fonte, importata_da)
    values (v_dir, v_tipo, v_numero, v_data, v_ced_id, v_ced, v_ces_id, v_ces, v_imponibile, v_imposta,
            case when v_totale_doc <> '' then storico_importo(v_totale_doc) else v_imponibile + v_imposta end,
            coalesce(nullif(storico_testo(v_doc, b || '/*[local-name()=''DatiGenerali'']/*[local-name()=''DatiGeneraliDocumento'']/*[local-name()=''Divisa'']'), ''), 'EUR'),
            v_testo, left(coalesce(p_nome_file, ''), 300), v_fonte, auth.uid())
    on conflict (cedente_id, tipo_documento, numero, data) do nothing
    returning id into v_id;

    if v_id is null then
        select id into v_id from fatture_storiche
         where cedente_id = v_ced_id and tipo_documento = v_tipo and numero = v_numero and data = v_data;
        return jsonb_build_object('esito', 'gia_presente', 'id', v_id, 'numero', v_numero, 'data', v_data);
    end if;
    return jsonb_build_object('esito', 'importata', 'id', v_id, 'numero', v_numero, 'data', v_data,
                              'direzione', v_dir);
end $$;

-- XML di una fattura dell'archivio, per vederla, stamparla o salvarla.
create function fattura_storica_xml(p_id uuid) returns text
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare v text;
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    select xml into v from fatture_storiche where id = p_id;
    if v is null then
        raise exception 'Fattura % non presente nell''archivio', p_id using errcode = 'P0002';
    end if;
    return v;
end $$;

revoke all on function storico_testo(xml, text), storico_importo(text), importa_fattura_storica(text, text, text),
    fattura_storica_xml(uuid) from public, anon, authenticated;
grant execute on function importa_fattura_storica(text, text, text), fattura_storica_xml(uuid) to authenticated;
