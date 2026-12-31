#pragma once

#include "modelli.h"

#include <QList>
#include <QMap>

namespace mdr {

struct RigaCarrello {
    QUuid articoloId;
    QString descrizione;
    QString reparto;
    AliquotaIva iva;
    Quantita quantita;
    Money prezzoUnitario;   // IVA inclusa
    Money sconto;           // sconto in euro sulla riga (tutto: a mano + promozione)
    bool dispositivoMedico = false;
    Money scontoPromo;      // parte di "sconto" che viene da una promozione (si ricalcola da sola)
    QString promozione;     // nome della promozione applicata, vuoto se nessuna
    QUuid promozioneId;     // la stessa promozione sul server (risultati in v_promozioni)

    Money scontoManuale() const { return sconto - scontoPromo; }

    Money totale() const { return prezzoUnitario * quantita - sconto; }
};

struct RiepilogoIva {
    Money lordo;
    Money imponibile;
    Money imposta;
};

// Scontrino in corso alla cassa. Nessuna dipendenza da UI o database.
class Carrello {
public:
    void aggiungi(const Articolo& a, Quantita q = Quantita::pezzi(1));
    void aggiungiRiga(const RigaCarrello& r) { m_righe.append(r); }
    void rimuovi(int indice);
    void quantitaRiga(int indice, Quantita q);   // azzera lo sconto della riga
    void scontoRiga(int indice, Money sconto);
    void scontoPercentualeRiga(int indice, int basisPoints);
    // Sconto sul totale, diviso tra le righe in proporzione al loro importo (il registratore lo
    // stampa riga per riga, il server non cambia); i centesimi che avanzano vanno sulla riga più
    // grande. false (e niente cambia) se l'importo non è tra 0 e il totale escluso.
    bool scontoTotale(Money importo);
    // Sconti delle promozioni, uno per riga: sostituiscono quelli di prima e lasciano gli sconti
    // fatti a mano (applicaPromozioni in promozioni.h).
    struct ScontoPromo {
        Money importo;
        QString nome;
        QUuid id;
    };
    void impostaScontiPromo(const QList<ScontoPromo>& sconti);
    void svuota();

    const QList<RigaCarrello>& righe() const { return m_righe; }
    bool vuoto() const { return m_righe.isEmpty(); }
    Money totale() const;

    // Raggruppa per aliquota (chiave = punti base) con scorporo sul totale di gruppo.
    QMap<int, RiepilogoIva> riepilogoIva() const;

    void aggiungiPagamento(const Pagamento& p) { m_pagamenti.append(p); }
    const QList<Pagamento>& pagamenti() const { return m_pagamenti; }
    Money pagato() const;
    Money residuo() const { return totale() - pagato() - m_credito; }   // > 0: manca; < 0: resto

    // Cambio merce: valore della merce resa, da scalare da questo scontrino.
    void impostaCredito(Money credito) { m_credito = credito; }
    Money credito() const { return m_credito; }
    // Lo stesso scontrino da emettere: il reso esce prima, rimborsato in contanti, e quei contanti
    // pagano questo (così registratore, server e cassetto tornano: nel cassetto resta la differenza).
    Carrello conCreditoIncassato() const;

    // Codice a barre da stampare in fondo (barcode.h, codiceScontrino); vuoto = niente
    void impostaCodiceBarre(const QString& codice) { m_codiceBarre = codice; }
    const QString& codiceBarre() const { return m_codiceBarre; }

    // Codice fiscale (o partita IVA) del cliente da stampare sul documento commerciale, già
    // normalizzato e controllato (codicefiscale.h); vuoto se il cliente non lo chiede.
    void impostaCodiceFiscale(const QString& cf);
    const QString& codiceFiscale() const { return m_codiceFiscale; }
    // Codice lotteria del cliente. Per legge non sta insieme al codice fiscale: l'ultimo scritto
    // toglie l'altro.
    void impostaCodiceLotteria(const QString& codice);
    const QString& codiceLotteria() const { return m_codiceLotteria; }
    // Il codice da mandare al registratore: vuoto se lo scontrino non partecipa (sotto 1 euro o
    // non pagato tutto con carta o bancomat).
    QString codiceLotteriaUtile() const;
    bool contieneDispositiviMedici() const;

private:
    QList<RigaCarrello> m_righe;
    QList<Pagamento> m_pagamenti;
    QString m_codiceFiscale;
    QString m_codiceLotteria;
    Money m_credito;
    QString m_codiceBarre;
};

} // namespace mdr
