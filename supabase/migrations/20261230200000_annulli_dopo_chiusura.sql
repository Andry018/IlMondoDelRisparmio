-- =============================================================================
-- Scontrino annullato dopo la sua chiusura Z (es. il giorno dopo). Il registratore conta
-- l'annullo nella giornata in cui si fa, il server lo toglieva da quella della vendita: non
-- quadravano più né la chiusura già fatta né quella nuova.
--
-- La cassa manda p_rt_azzeramento, l'azzeramento in cui è uscito l'annullo, solo in questo caso;
-- senza, l'annullo è della stessa giornata della vendita, come prima.
-- =============================================================================

alter table vendite add column annullo_azzeramento int check (annullo_azzeramento > 0);
comment on column vendite.annullo_azzeramento is
    'Azzeramento in cui è uscito l''annullo, se diverso da rt_azzeramento (scontrino di prima dell''ultima Z)';

-- Per ogni chiusura si cercano i suoi annulli
create index vendite_annulli_azzeramento on vendite (rt_matricola, (coalesce(annullo_azzeramento, rt_azzeramento)))
    where stato = 'annullata';

drop function annulla_vendita(uuid, uuid);

create function annulla_vendita(p_vendita_id uuid, p_operatore_id uuid default null,
                                p_rt_azzeramento int default null) returns void
language plpgsql security definer set search_path = public, pg_temp as $$
declare
    v_vendita   record;
    v_operatore uuid;
begin
    perform richiedi_ruolo('amministratore', 'responsabile', 'cassiere');

    select tipo, stato, rt_azzeramento into v_vendita from vendite where id = p_vendita_id for update;
    if not found then
        raise exception 'Vendita % inesistente', p_vendita_id;
    end if;
    if v_vendita.tipo <> 'vendita' then
        raise exception 'Vendita % non annullabile: è un reso', p_vendita_id;
    end if;
    if v_vendita.stato = 'annullata' then
        return;   -- reinvio dello stesso annullo
    end if;

    v_operatore := coalesce(p_operatore_id, (select id from operatori where id = auth.uid()));
    if v_operatore is not null and not exists (select 1 from operatori where id = v_operatore) then
        raise exception 'Operatore % inesistente', v_operatore;
    end if;

    update vendite
       set stato = 'annullata',
           -- un numero senza senso non ferma un annullo già uscito dal registratore
           annullo_azzeramento = case when p_rt_azzeramento > 0 then nullif(p_rt_azzeramento, v_vendita.rt_azzeramento) end
     where id = p_vendita_id;

    insert into movimenti_magazzino (articolo_id, causale, quantita, vendita_id, operatore_id)
    select articolo_id, 'annullo_vendita', quantita, p_vendita_id, v_operatore
      from vendite_righe
     where vendita_id = p_vendita_id and articolo_id is not null;
end $$;

revoke all on function annulla_vendita(uuid, uuid, int) from public, anon;
grant execute on function annulla_vendita(uuid, uuid, int) to authenticated;

-- Le stesse colonne di prima: vendite lorde e resi della giornata, annulli fatti nella giornata.
create or replace view v_riconciliazione_chiusure with (security_invoker = true) as
select c.id as chiusura_id,
       c.terminale_id,
       c.rt_matricola,
       c.rt_azzeramento,
       c.data_ora,
       c.totale                            as totale_rt,
       t.netto                             as totale_server,
       c.totale - t.netto                  as differenza,
       c.totale_vendite                    as vendite_rt,
       coalesce(v.vendite, 0)              as vendite_server,
       c.totale_resi                       as resi_rt,
       coalesce(v.resi, 0)                 as resi_server,
       c.totale_annulli                    as annulli_rt,
       coalesce(a.annulli, 0)              as annulli_server,
       c.numero_documenti                  as documenti_rt,
       coalesce(v.documenti, 0)            as documenti_server,
       c.totale = t.netto
         and (c.numero_documenti is null or c.numero_documenti = coalesce(v.documenti, 0)) as quadra
  from chiusure_rt c
  left join lateral (
        select sum(totale) filter (where tipo = 'vendita') as vendite,
               sum(totale) filter (where tipo = 'reso')    as resi,
               count(*)    filter (where tipo = 'vendita') as documenti
          from vendite
         where rt_matricola = c.rt_matricola and rt_azzeramento = c.rt_azzeramento) v on true
  left join lateral (
        select sum(totale) as annulli
          from vendite
         where stato = 'annullata' and rt_matricola = c.rt_matricola
           and coalesce(annullo_azzeramento, rt_azzeramento) = c.rt_azzeramento) a on true
 cross join lateral (
        select coalesce(v.vendite, 0) - coalesce(a.annulli, 0) - coalesce(v.resi, 0) as netto) t;

create or replace view v_riconciliazione_chiusure_aliquote with (security_invoker = true) as
select c.id as chiusura_id,
       c.terminale_id,
       c.rt_matricola,
       c.rt_azzeramento,
       k.aliquota_bp,
       k.natura,
       a.totale                                as totale_rt,
       coalesce(k.totale, 0)                   as totale_server,
       coalesce(a.totale, 0) - coalesce(k.totale, 0) as differenza
  from chiusure_rt c
 cross join lateral (
        select x.aliquota_bp, x.natura, sum(x.totale)::numeric as totale
          from (select r.aliquota_bp, r.natura, case v.tipo when 'reso' then -r.totale else r.totale end as totale
                  from vendite v join vendite_righe r on r.vendita_id = v.id
                 where v.rt_matricola = c.rt_matricola and v.rt_azzeramento = c.rt_azzeramento
                   -- annullate nella stessa giornata: si tolgono da sole, qui restano fuori
                   and (v.stato = 'completata' or v.annullo_azzeramento is not null)
                union all
                select r.aliquota_bp, r.natura, -r.totale
                  from vendite v join vendite_righe r on r.vendita_id = v.id
                 where v.stato = 'annullata' and v.annullo_azzeramento is not null
                   and v.rt_matricola = c.rt_matricola
                   and coalesce(v.annullo_azzeramento, v.rt_azzeramento) = c.rt_azzeramento
                union all
                select z.aliquota_bp, z.natura, 0 from chiusure_rt_aliquote z where z.chiusura_id = c.id) x
         group by x.aliquota_bp, x.natura) k
  left join chiusure_rt_aliquote a
         on a.chiusura_id = c.id and a.aliquota_bp = k.aliquota_bp and a.natura is not distinct from k.natura;
