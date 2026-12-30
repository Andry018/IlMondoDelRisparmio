-- =============================================================================
-- Riepilogo delle variazioni dopo ogni carico (richiesta dell'utente del 30/12/2026).
-- Fin qui i prezzi da rivedere valevano solo per gli articoli con un ricarico impostato: per tutti
-- gli altri (più della metà) il costo poteva superare il prezzo senza nessun avviso.
-- 1. variazioni_carico: ogni articolo del carico con costo prima e dopo, prezzo e prezzo proposto;
-- 2. v_prezzi_da_rivedere e proposta_prezzi: anche gli articoli senza ricarico.
-- Senza ricarico il prezzo proposto tiene lo stesso guadagno in percentuale dell'ultimo prezzo
-- fissato, e non scende mai sotto il pareggio (costo + IVA).
-- =============================================================================

create function prezzo_stesso_guadagno(p_prezzo bigint, p_costo_prima bigint, p_costo bigint, p_aliquota_bp int)
returns bigint
language sql immutable set search_path = public, pg_temp as $$
    select greatest(case when p_costo_prima > 0 then round(p_prezzo::numeric * p_costo / p_costo_prima)::bigint end,
                    prezzo_da_ricarico(p_costo, 0, p_aliquota_bp))
$$;

-- Senza ricarico un aumento piccolo (prezzo proposto entro il 2%) resta solo nel riepilogo del
-- carico: qui si avvisa se cambia davvero qualcosa o se si vende in perdita.
create or replace view v_prezzi_da_rivedere with (security_invoker = true) as
with storia as (
    select p.id, p.articolo_id, p.origine, p.cambiato_at,
           p.prezzo_vendita - lag(p.prezzo_vendita) over w as variazione_prezzo,
           p.costo_ultimo - lag(p.costo_ultimo) over w as variazione_costo
      from articoli_prezzi p
    window w as (partition by p.articolo_id order by p.cambiato_at, p.id)),
ultimi as (
    select s.articolo_id,
           max(s.id) filter (where s.variazione_costo > 0)                                         as costo_salito_id,
           max(s.cambiato_at) filter (where s.variazione_costo > 0)                                as costo_salito_at,
           max(s.id) filter (where s.variazione_prezzo <> 0 or s.origine in ('iniziale', 'confermato')) as prezzo_fissato_id
      from storia s
     group by s.articolo_id),
righe as (
    select a.id, a.codice, a.descrizione, f.ragione_sociale, r.numero_rt, a.costo_ultimo, a.ricarico_bp, a.prezzo_vendita,
           case when a.ricarico_bp is not null then prezzo_da_ricarico(a.costo_ultimo, a.ricarico_bp, al.basis_points)
                else prezzo_stesso_guadagno(pf.prezzo_vendita, pf.costo_ultimo, a.costo_ultimo, al.basis_points) end as proposto,
           prezzo_da_ricarico(a.costo_ultimo, 0, al.basis_points) as pareggio,
           u.costo_salito_at
      from articoli a
      join ultimi u on u.articolo_id = a.id
      join reparti r on r.id = a.reparto_id
      join aliquote_iva al on al.id = r.aliquota_id
      left join articoli_prezzi pf on pf.id = u.prezzo_fissato_id
      left join fornitori f on f.id = a.fornitore_abituale_id
     where a.attivo and a.costo_ultimo > 0 and a.prezzo_vendita > 0
       and u.costo_salito_id > coalesce(u.prezzo_fissato_id, 0))
select id as articolo_id, codice, descrizione, ragione_sociale as fornitore, numero_rt as numero_reparto,
       costo_ultimo, ricarico_bp, prezzo_vendita as prezzo_attuale, proposto as prezzo_proposto, costo_salito_at
  from righe
 where proposto > prezzo_vendita
   and (ricarico_bp is not null or prezzo_vendita < pareggio or proposto * 100 >= prezzo_vendita * 102);

create or replace function proposta_prezzi(p jsonb default '{}')
returns table (articolo_id uuid, codice text, descrizione text, fornitore text, numero_reparto smallint,
               aliquota_bp int, costo_ultimo bigint, ricarico_bp int, ricarico_usato_bp int,
               prezzo_attuale bigint, prezzo_proposto bigint, differenza bigint, da_rivedere boolean)
language plpgsql stable set search_path = public, pg_temp as $$
declare
    v_predefinito int := (p ->> 'ricarico_predefinito_bp')::int;
    v_testo text := nullif(trim(coalesce(p ->> 'testo', '')), '');
begin
    perform richiedi_ruolo('amministratore', 'responsabile');
    return query
    with rivedere as materialized (select d.articolo_id, d.prezzo_proposto from v_prezzi_da_rivedere d)
    select a.id, a.codice, a.descrizione, f.ragione_sociale, r.numero_rt, al.basis_points,
           a.costo_ultimo, a.ricarico_bp, coalesce(a.ricarico_bp, v_predefinito),
           a.prezzo_vendita, n.proposto, n.proposto - a.prezzo_vendita, d.articolo_id is not null
      from articoli a
      join reparti r on r.id = a.reparto_id
      join aliquote_iva al on al.id = r.aliquota_id
      left join fornitori f on f.id = a.fornitore_abituale_id
      left join rivedere d on d.articolo_id = a.id
      -- Senza ricarico, né suo né indicato: vale il prezzo proposto da v_prezzi_da_rivedere
      cross join lateral (select coalesce(prezzo_da_ricarico(a.costo_ultimo, coalesce(a.ricarico_bp, v_predefinito),
                                                             al.basis_points), d.prezzo_proposto) as proposto) n
     where a.attivo and a.costo_ultimo > 0
       and n.proposto is not null
       and (p ->> 'fornitore_id' is null or a.fornitore_abituale_id = (p ->> 'fornitore_id')::uuid)
       and (p ->> 'numero_reparto' is null or r.numero_rt = (p ->> 'numero_reparto')::smallint)
       and (p ->> 'categoria_id' is null or a.categoria_id = (p ->> 'categoria_id')::int)
       and (p -> 'articoli' is null or a.id in (select x::uuid from jsonb_array_elements_text(p -> 'articoli') x))
       and (v_testo is null or a.codice ilike '%' || v_testo || '%' or a.descrizione ilike '%' || v_testo || '%')
       and (not coalesce((p ->> 'solo_da_rivedere')::boolean, false) or d.articolo_id is not null)
     order by a.descrizione
     limit least(coalesce((p ->> 'limite')::int, 2000), 5000);
end $$;

-- Un articolo per riga; se compare più volte nel carico vale il costo dell'ultima riga (è quello
-- che resta nell'articolo). costo_prima e prezzo_prima: com'erano subito prima del carico (null se
-- l'articolo non c'era). sospetto: costo più che triplicato o sceso sotto un terzo, di solito è il
-- costo della confezione al posto del pezzo (o il contrario).
create function variazioni_carico(p_documento uuid)
returns table (articolo_id uuid, codice text, descrizione text, quantita bigint, aliquota_bp int, ricarico_bp int,
               costo_prima bigint, costo_ora bigint, prezzo_prima bigint, prezzo_attuale bigint,
               prezzo_proposto bigint, in_perdita boolean, sospetto boolean)
language plpgsql stable security definer set search_path = public, pg_temp as $$
declare
    v_quando timestamptz;
begin
    perform richiedi_ruolo('amministratore', 'responsabile', 'magazziniere');
    select d.created_at into v_quando from documenti d where d.id = p_documento and d.tipo = 'carico_fornitore';
    if not found then
        raise exception 'Carico % inesistente', p_documento;
    end if;
    return query
    with merce as (
        select dr.articolo_id as id, sum(dr.quantita)::bigint as pezzi,
               (array_agg(dr.prezzo_unitario order by dr.riga desc))[1] as costo
          from documenti_righe dr
         where dr.documento_id = p_documento and dr.articolo_id is not null
         group by dr.articolo_id)
    select a.id, a.codice, a.descrizione, m.pezzi, al.basis_points, a.ricarico_bp,
           s.costo_ultimo, m.costo, s.prezzo_vendita, a.prezzo_vendita,
           case when m.costo <= 0 then null
                when a.ricarico_bp is not null then prezzo_da_ricarico(m.costo, a.ricarico_bp, al.basis_points)
                when s.costo_ultimo > 0 or a.prezzo_vendita < prezzo_da_ricarico(m.costo, 0, al.basis_points)
                    then prezzo_stesso_guadagno(s.prezzo_vendita, s.costo_ultimo, m.costo, al.basis_points) end,
           a.prezzo_vendita < prezzo_da_ricarico(m.costo, 0, al.basis_points),
           coalesce(s.costo_ultimo > 0 and m.costo > 0 and (m.costo > s.costo_ultimo * 3 or m.costo * 3 < s.costo_ultimo), false)
      from merce m
      join articoli a on a.id = m.id
      join reparti r on r.id = a.reparto_id
      join aliquote_iva al on al.id = r.aliquota_id
      left join lateral (select p.costo_ultimo, p.prezzo_vendita from articoli_prezzi p
                          where p.articolo_id = a.id and p.cambiato_at < v_quando
                          order by p.cambiato_at desc, p.id desc limit 1) s on true
     order by a.descrizione;
end $$;

revoke all on function prezzo_stesso_guadagno(bigint, bigint, bigint, int), variazioni_carico(uuid) from public, anon;
grant execute on function prezzo_stesso_guadagno(bigint, bigint, bigint, int), variazioni_carico(uuid) to authenticated;
