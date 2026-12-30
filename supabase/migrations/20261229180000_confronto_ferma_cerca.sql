-- Gestione: confronto degli incassi tra anni, merce ferma, ricerca unica.
-- Solo lettura; i permessi sulle righe restano quelli delle tabelle (security invoker).

-- Incassi per anno e mese (come il cruscotto: totale delle vendite meno i resi, giorno di Roma).
-- Per confrontare l'anno in corso alla pari con gli altri:
--   finora      da gennaio allo stesso giorno di p_oggi, per ogni anno
--   mese_finora nel mese di p_oggi, fino allo stesso giorno
create function incassi_mensili(p_oggi date default null) returns jsonb
language plpgsql stable set search_path = public, pg_temp as $$
declare
    v_oggi date := p_oggi;
    r jsonb;
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    -- Se le vendite si fermano prima di oggi (dati importati), il confronto si ferma lì anche per gli altri anni
    if v_oggi is null then
        select least((now() at time zone 'Europe/Rome')::date, (max(data_ora) at time zone 'Europe/Rome')::date)
          into v_oggi from vendite;
    end if;
    with g as (
        select (data_ora at time zone 'Europe/Rome')::date as giorno,
               sum(case tipo when 'reso' then -totale else totale end)::bigint as incasso,
               count(*) filter (where tipo = 'vendita') as scontrini
          from vendite
         where stato = 'completata'
         group by 1),
    m as (
        select extract(year from giorno)::int as anno, extract(month from giorno)::int as mese,
               sum(incasso)::bigint as incasso, sum(scontrini)::bigint as scontrini
          from g group by 1, 2),
    f as (
        select extract(year from giorno)::int as anno,
               sum(incasso)::bigint as incasso, sum(scontrini)::bigint as scontrini,
               coalesce(sum(incasso) filter (where extract(month from giorno) = extract(month from v_oggi)), 0)::bigint as mese
          from g where to_char(giorno, 'MMDD') <= to_char(v_oggi, 'MMDD')
         group by 1)
    select jsonb_build_object(
        'oggi', v_oggi,
        'dal', (select min(giorno) from g),
        'mesi', (select coalesce(jsonb_agg(jsonb_build_object('anno', anno, 'mese', mese, 'incasso', incasso,
                                                              'scontrini', scontrini) order by anno, mese), '[]') from m),
        'finora', (select coalesce(jsonb_agg(jsonb_build_object('anno', anno, 'incasso', incasso, 'scontrini', scontrini,
                                                                'mese_finora', mese) order by anno), '[]') from f))
      into r;
    return r;
end $$;

-- Articoli attivi in giacenza, né venduti né arrivati dal fornitore negli ultimi p_mesi mesi.
-- valore = giacenza al costo ultimo (0 se il costo non c'è). storico_dal: prima vendita conosciuta;
-- se è più recente del periodo chiesto l'elenco non è affidabile e il programma lo dice.
create function merce_ferma(p_mesi int default 6, p_limite int default 2000) returns jsonb
language plpgsql stable set search_path = public, pg_temp as $$
declare
    v_da timestamptz;
    r jsonb;
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    if p_mesi is null or p_mesi < 1 or p_mesi > 60 then
        raise exception 'Mesi non validi: da 1 a 60';
    end if;
    v_da := now() - make_interval(months => p_mesi);
    with venduti as (
        select vr.articolo_id, max(v.data_ora) as ultima
          from vendite_righe vr join vendite v on v.id = vr.vendita_id
         where v.stato = 'completata' and v.tipo = 'vendita' and vr.articolo_id is not null
         group by 1),
    arrivi as (
        select articolo_id, max(data_ora) as ultimo
          from movimenti_magazzino where causale = 'carico_fornitore' group by 1),
    ferma as (
        select a.id, a.codice, a.descrizione, a.prezzo_vendita, a.costo_ultimo, g.quantita as giacenza,
               round(g.quantita::numeric * a.costo_ultimo / 1000)::bigint as valore,
               u.ultima as ultima_vendita, c.ultimo as ultimo_carico, f.ragione_sociale as fornitore
          from articoli a
          join giacenze g on g.articolo_id = a.id
          left join venduti u on u.articolo_id = a.id
          left join arrivi c on c.articolo_id = a.id
          left join fornitori f on f.id = a.fornitore_abituale_id
         where a.attivo and g.quantita > 0
           and coalesce(u.ultima, '-infinity') < v_da
           and coalesce(c.ultimo, '-infinity') < v_da)
    select jsonb_build_object(
        'articoli', (select count(*) from ferma),
        'valore', (select coalesce(sum(valore), 0)::bigint from ferma),
        'senza_costo', (select count(*) from ferma where costo_ultimo = 0),
        'storico_dal', (select min(data_ora) from vendite),
        'righe', (select coalesce(jsonb_agg(to_jsonb(x) order by x.valore desc, x.descrizione, x.codice), '[]')
                    from (select * from ferma order by valore desc, descrizione, codice limit p_limite) x))
      into r;
    return r;
end $$;

-- Una casella per tutto. Ogni parola deve esserci, in qualunque ordine. Il magazziniere trova solo gli
-- articoli. Scontrini: numero "42-8" (azzeramento-numero) o importo "12,50".
create function cerca_ovunque(p_testo text, p_limite int default 6) returns jsonb
language plpgsql stable set search_path = public, pg_temp as $$
declare
    v_testo   text := regexp_replace(btrim(coalesce(p_testo, '')), '\s+', ' ', 'g');
    v_parole  text[];
    v_inizio  text;
    v_tutto   boolean := ha_ruolo('amministratore', 'responsabile');
    v_numero  text[];
    v_importo bigint;
    r jsonb;
begin
    perform richiedi_ruolo('amministratore', 'responsabile', 'magazziniere');
    if char_length(v_testo) < 2 then
        return '{}'::jsonb;
    end if;
    v_testo := left(v_testo, 100);
    p_limite := least(greatest(coalesce(p_limite, 6), 1), 20);
    -- % _ e \ sono lettere come le altre
    v_inizio := regexp_replace(v_testo, '([\\%_])', '\\\1', 'g') || '%';
    select array_agg('%' || regexp_replace(p, '([\\%_])', '\\\1', 'g') || '%') into v_parole
      from unnest(string_to_array(v_testo, ' ')) p;

    r := jsonb_build_object('articoli', (
        select coalesce(jsonb_agg(to_jsonb(x) - 'ordine' order by x.ordine, x.descrizione, x.codice), '[]')
          from (select a.id, a.codice, a.descrizione, a.prezzo_vendita, a.attivo, coalesce(g.quantita, 0) as giacenza,
                       case when lower(a.codice) = lower(v_testo) or b.articolo_id is not null then 0
                            when not a.attivo then 3
                            when a.descrizione ilike v_inizio or a.codice ilike v_inizio then 1 else 2 end as ordine
                  from articoli a
                  left join giacenze g on g.articolo_id = a.id
                  left join articoli_barcode b on b.articolo_id = a.id and b.barcode = v_testo
                 where b.articolo_id is not null or a.codice ilike v_inizio or a.descrizione ilike all (v_parole)
                 order by ordine, a.descrizione, a.codice limit p_limite) x));
    if not v_tutto then
        return r;
    end if;

    r := r || jsonb_build_object(
        'clienti', (
            select coalesce(jsonb_agg(to_jsonb(x) order by x.nome_completo), '[]')
              from (select c.id, c.codice, c.partita_iva, c.codice_fiscale, c.comune, c.ragione_sociale, c.cognome, c.nome,
                           coalesce(c.ragione_sociale, concat_ws(' ', c.cognome, c.nome)) as nome_completo
                      from clienti c
                     where concat_ws(' ', c.ragione_sociale, c.cognome, c.nome, c.codice, c.partita_iva, c.codice_fiscale,
                                     c.telefono, c.tessera) ilike all (v_parole)
                     order by nome_completo limit p_limite) x),
        'fornitori', (
            select coalesce(jsonb_agg(to_jsonb(x) order by x.ragione_sociale), '[]')
              from (select f.id, f.codice, f.ragione_sociale, f.partita_iva, f.comune
                      from fornitori f
                     where concat_ws(' ', f.ragione_sociale, f.codice, f.partita_iva, f.telefono) ilike all (v_parole)
                     order by f.ragione_sociale limit p_limite) x),
        'fatture', (
            select coalesce(jsonb_agg(to_jsonb(x) order by x.data desc, x.numero desc), '[]')
              from (select * from (
                        select v.id, false as storica, 'emessa' as direzione, v.numero_documento as numero, v.data,
                               v.cliente as controparte, v.totale from v_fatture v
                        union all
                        select s.id, true, s.direzione::text, s.numero, s.data, s.controparte, s.totale from v_fatture_storiche s) t
                     where concat_ws(' ', t.numero, t.controparte) ilike all (v_parole)
                     order by t.data desc, t.numero desc limit p_limite) x));

    v_numero := regexp_match(v_testo, '^(\d{1,4})[-/ ](\d{1,4})$');
    if v_testo ~ '^\d{1,7}[.,]\d{2}$' then
        v_importo := replace(replace(v_testo, ',', ''), '.', '')::bigint;
    end if;
    r := r || jsonb_build_object('scontrini', (
        select coalesce(jsonb_agg(to_jsonb(x) order by x.data_ora desc), '[]')
          from (select v.id, v.data_ora, v.tipo, v.stato, v.terminale_id, v.rt_azzeramento, v.rt_numero, v.totale
                  from vendite v
                 where (v_numero is not null and v.rt_azzeramento = v_numero[1]::int and v.rt_numero = v_numero[2]::int)
                    or (v_importo is not null and v.totale = v_importo)
                 order by v.data_ora desc limit p_limite) x));
    return r;
end $$;

revoke all on function incassi_mensili(date), merce_ferma(int, int), cerca_ovunque(text, int) from public, anon;
grant execute on function incassi_mensili(date), merce_ferma(int, int), cerca_ovunque(text, int) to authenticated;
