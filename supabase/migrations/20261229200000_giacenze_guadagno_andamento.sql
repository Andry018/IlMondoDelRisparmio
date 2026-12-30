-- Gestione: giacenze sotto zero da ricontare, guadagno di un periodo, andamento di un articolo.
-- Solo lettura; la conta si registra con rettifica_inventario. Permessi sulle righe delle tabelle.

-- Costo netto di ogni articolo nel tempo, dallo storico dei prezzi. Prima del primo costo conosciuto
-- vale quello (le vendite importate non hanno il costo di allora). I costi a zero non contano.
create view v_costi_articoli with (security_invoker = true) as
select articolo_id, costo_ultimo as costo,
       case when row_number() over w = 1 then '-infinity'::timestamptz else cambiato_at end as da,
       coalesce(lead(cambiato_at) over w, 'infinity'::timestamptz) as a
  from articoli_prezzi
 where costo_ultimo > 0
window w as (partition by articolo_id order by cambiato_at, id);

-- Articoli attivi con la giacenza sotto zero, dai più venduti nell'ultimo anno di vendite conosciute:
-- sono quelli dove la conta serve di più.
create function giacenze_da_controllare(p_limite int default 300) returns jsonb
language plpgsql stable set search_path = public, pg_temp as $$
declare
    v_da timestamptz;
    r jsonb;
begin
    perform richiedi_ruolo('amministratore', 'responsabile', 'magazziniere');
    select max(data_ora) - interval '1 year' into v_da from vendite;
    with sotto as (
        select a.id, a.codice, a.descrizione, a.unita, g.quantita as giacenza
          from articoli a join giacenze g on g.articolo_id = a.id
         where a.attivo and g.quantita < 0),
    venduti as (
        select vr.articolo_id, max(v.data_ora) as ultima,
               sum(case v.tipo when 'reso' then -vr.quantita else vr.quantita end)::bigint as quantita
          from vendite v join vendite_righe vr on vr.vendita_id = v.id
         where v.stato = 'completata' and v.data_ora >= v_da and vr.articolo_id is not null
         group by 1),
    scelti as (
        select s.*, coalesce(u.quantita, 0) as venduto_anno, u.ultima as ultima_vendita,
               row_number() over (order by coalesce(u.quantita, 0) desc, s.descrizione, s.codice) as ordine
          from sotto s left join venduti u on u.articolo_id = s.id
         order by ordine limit least(greatest(coalesce(p_limite, 300), 1), 2000))
    select jsonb_build_object(
        'articoli', (select count(*) from sotto),
        'righe', (select coalesce(jsonb_agg(to_jsonb(x) - 'ordine' || jsonb_build_object('barcode',
                             (select coalesce(jsonb_agg(b.barcode), '[]') from articoli_barcode b where b.articolo_id = x.id))
                         order by x.ordine), '[]') from scelti x))
      into r;
    return r;
end $$;

-- Guadagno = venduto senza IVA meno il costo. Le righe senza articolo (tasti dei reparti) o senza costo
-- restano fuori dal guadagno e si contano a parte (senza_costo), così la percentuale è vera.
--   in_perdita: articoli venduti sotto costo (di solito il costo è quello della confezione, non del pezzo)
--   articoli: i p_limite che rendono di più; scarsi: quelli sotto il 10% di margine, dal peggiore
create function guadagno(p_dal date, p_al date, p_limite int default 1000) returns jsonb
language plpgsql stable set search_path = public, pg_temp as $$
declare
    r jsonb;
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    if p_dal is null or p_al is null or p_al < p_dal then
        raise exception 'Periodo non valido';
    end if;
    p_limite := least(greatest(coalesce(p_limite, 1000), 1), 5000);
    with righe as materialized (
        select date_trunc('month', v.data_ora at time zone 'Europe/Rome')::date as mese,
               vr.articolo_id, vr.numero_reparto, c.costo is not null as noto,
               s.segno * vr.quantita as quantita, s.segno * vr.totale as totale,
               s.segno * round(vr.totale * 10000.0 / (10000 + vr.aliquota_bp))::bigint as netto,
               s.segno * round(vr.quantita::numeric * c.costo / 1000)::bigint as costo
          from vendite v
          cross join lateral (select case v.tipo when 'reso' then -1 else 1 end as segno) s
          join vendite_righe vr on vr.vendita_id = v.id
          left join v_costi_articoli c on c.articolo_id = vr.articolo_id and v.data_ora >= c.da and v.data_ora < c.a
         where v.stato = 'completata'
           and v.data_ora >= p_dal::timestamp at time zone 'Europe/Rome'
           and v.data_ora < (p_al + 1)::timestamp at time zone 'Europe/Rome'),
    per_articolo as (
        select articolo_id, sum(quantita)::bigint as quantita, sum(totale)::bigint as totale, sum(netto)::bigint as netto,
               sum(costo)::bigint as costo, sum(netto - costo)::bigint as guadagno
          from righe where noto group by 1),
    articoli_noti as (
        select a.codice, a.descrizione, p.quantita, p.totale, p.netto, p.costo, p.guadagno,
               case when p.netto > 0 then round(p.guadagno * 10000.0 / p.netto)::int end as margine_bp
          from per_articolo p join articoli a on a.id = p.articolo_id)
    select jsonb_build_object(
        'totale', (select jsonb_build_object(
            'netto', coalesce(sum(netto) filter (where noto), 0)::bigint,
            'costo', coalesce(sum(costo), 0)::bigint,
            'guadagno', coalesce(sum(netto - costo), 0)::bigint,
            'senza_costo', coalesce(sum(totale) filter (where not noto), 0)::bigint) from righe),
        'mesi', (select coalesce(jsonb_agg(to_jsonb(x) order by x.mese), '[]') from (
            select mese, coalesce(sum(netto) filter (where noto), 0)::bigint as netto, coalesce(sum(costo), 0)::bigint as costo,
                   coalesce(sum(netto - costo), 0)::bigint as guadagno,
                   coalesce(sum(totale) filter (where not noto), 0)::bigint as senza_costo
              from righe group by 1) x),
        'reparti', (select coalesce(jsonb_agg(to_jsonb(x) order by x.guadagno desc), '[]') from (
            select g.*, rp.descrizione from (
                select numero_reparto, coalesce(sum(netto) filter (where noto), 0)::bigint as netto,
                       coalesce(sum(costo), 0)::bigint as costo, coalesce(sum(netto - costo), 0)::bigint as guadagno,
                       coalesce(sum(totale) filter (where not noto), 0)::bigint as senza_costo
                  from righe group by 1) g
              left join reparti rp on rp.numero_rt = g.numero_reparto) x),
        'articoli_venduti', (select count(*) from articoli_noti),
        'in_perdita', (select jsonb_build_object('articoli', count(*), 'importo', coalesce(-sum(guadagno), 0)::bigint)
                         from articoli_noti where guadagno < 0),
        'articoli', (select coalesce(jsonb_agg(to_jsonb(x) order by x.guadagno desc, x.descrizione, x.codice), '[]')
                       from (select * from articoli_noti order by guadagno desc, descrizione, codice limit p_limite) x),
        'scarsi', (select coalesce(jsonb_agg(to_jsonb(x) order by x.guadagno, x.descrizione, x.codice), '[]')
                     from (select * from articoli_noti where netto > 0 and margine_bp < 1000
                            order by guadagno, descrizione, codice limit p_limite) x))
      into r;
    return r;
end $$;

-- Vendite di un articolo: ultimi 12 mesi (anche quelli a zero), totali per anno, ultimi arrivi.
create function andamento_articolo(p_articolo_id uuid, p_oggi date default null) returns jsonb
language plpgsql stable set search_path = public, pg_temp as $$
declare
    v_oggi date := coalesce(p_oggi, (now() at time zone 'Europe/Rome')::date);
    r jsonb;
begin
    perform richiedi_ruolo('amministratore', 'responsabile', 'magazziniere');
    with righe as materialized (
        select (v.data_ora at time zone 'Europe/Rome')::date as giorno,
               s.segno * vr.quantita as quantita, s.segno * vr.totale as totale,
               s.segno * (round(vr.totale * 10000.0 / (10000 + vr.aliquota_bp))
                          - round(vr.quantita::numeric * c.costo / 1000))::bigint as guadagno
          from vendite_righe vr
          join vendite v on v.id = vr.vendita_id
          cross join lateral (select case v.tipo when 'reso' then -1 else 1 end as segno) s
          left join v_costi_articoli c on c.articolo_id = vr.articolo_id and v.data_ora >= c.da and v.data_ora < c.a
         where vr.articolo_id = p_articolo_id and v.stato = 'completata')
    select jsonb_build_object(
        'mesi', (select jsonb_agg(jsonb_build_object('mese', m::date, 'quantita', q) order by m) from (
            select m, (select coalesce(sum(quantita), 0)::bigint from righe
                        where giorno >= m::date and giorno < (m + interval '1 month')::date) as q
              from generate_series(date_trunc('month', v_oggi::timestamp) - interval '11 months',
                                   date_trunc('month', v_oggi::timestamp), interval '1 month') m) x),
        'anni', (select coalesce(jsonb_agg(to_jsonb(x) order by x.anno desc), '[]') from (
            select extract(year from giorno)::int as anno, sum(quantita)::bigint as quantita, sum(totale)::bigint as totale,
                   sum(guadagno)::bigint as guadagno from righe group by 1) x),
        'arrivi', (select coalesce(jsonb_agg(to_jsonb(x) order by x.data_ora desc), '[]') from (
            select mm.data_ora, mm.quantita, mm.costo_unitario, f.ragione_sociale as fornitore
              from movimenti_magazzino mm
              left join documenti d on d.id = mm.documento_id
              left join fornitori f on f.id = d.fornitore_id
             where mm.articolo_id = p_articolo_id and mm.causale = 'carico_fornitore'
             order by mm.data_ora desc, mm.id desc limit 5) x))
      into r;
    return r;
end $$;

revoke all on function giacenze_da_controllare(int), guadagno(date, date, int), andamento_articolo(uuid, date) from public, anon;
grant execute on function giacenze_da_controllare(int), guadagno(date, date, int), andamento_articolo(uuid, date) to authenticated;
revoke all on v_costi_articoli from anon;
grant select on v_costi_articoli to authenticated;
