#include "aspettocassa.h"

#include "stile.h"

#include <QApplication>
#include <algorithm>
#include <QPalette>
#include <QSettings>
#include <QStyle>
#include <QStyleFactory>

namespace mdr {

namespace {

AspettoCassa::Testo testoDa(int scala)
{
    if (scala >= 130)
        return AspettoCassa::Testo::MoltoGrande;
    if (scala >= 115)
        return AspettoCassa::Testo::Grande;
    return AspettoCassa::Testo::Normale;
}

// Nel file, nell'ordine di TastoPagina::Tipo
const QStringList kTipiTasto{QStringLiteral("azione"), QStringLiteral("articolo"), QStringLiteral("reparto"), QStringLiteral("banconota")};

} // namespace

const QList<ColoreTasto>& coloriTasti()
{
    static const QList<ColoreTasto> elenco{
        {QStringLiteral("verde"), QStringLiteral("Verde acqua"), QColor(0x00, 0x79, 0x6b)},
        {QStringLiteral("blu"), QStringLiteral("Blu"), QColor(0x15, 0x65, 0xc0)},
        {QStringLiteral("viola"), QStringLiteral("Viola"), QColor(0x6a, 0x1b, 0x9a)},
        {QStringLiteral("rosso"), QStringLiteral("Rosso"), QColor(0xc6, 0x28, 0x28)},
        {QStringLiteral("arancio"), QStringLiteral("Arancio"), QColor(0xc8, 0x55, 0x1b)},
        {QStringLiteral("marrone"), QStringLiteral("Marrone"), QColor(0x5d, 0x40, 0x37)},
        {QStringLiteral("grigio"), QStringLiteral("Grigio"), QColor(0x45, 0x5a, 0x64)},
    };
    return elenco;
}

QColor coloreTasto(const QString& nome)
{
    for (const auto& c : coloriTasti())
        if (c.nome == nome)
            return c.sfondo;
    return coloriTasti().first().sfondo;
}

QString nomePannello(Pannello p)
{
    switch (p) {
    case Pannello::Scontrino: return QStringLiteral("Scontrino e totale");
    case Pannello::Giornale: return QStringLiteral("Giornale del registratore");
    case Pannello::Tasti: return QStringLiteral("Tasti reparto e rapidi");
    case Pannello::Tastierino: return QStringLiteral("Tastierino numerico");
    case Pannello::Comandi: return QStringLiteral("Comandi (pagamenti, sconto…)");
    case Pannello::Contanti: return QStringLiteral("Contanti fissi (banconote, monete, resto)");
    }
    return {};
}

QString chiavePannello(Pannello p)
{
    switch (p) {
    case Pannello::Scontrino: return QStringLiteral("scontrino");
    case Pannello::Giornale: return QStringLiteral("giornale");
    case Pannello::Tasti: return QStringLiteral("tasti");
    case Pannello::Tastierino: return QStringLiteral("tastierino");
    case Pannello::Comandi: return QStringLiteral("comandi");
    case Pannello::Contanti: return QStringLiteral("contanti");
    }
    return {};
}

QList<Pannello> tuttiIPannelli()
{
    return {Pannello::Scontrino, Pannello::Giornale, Pannello::Tasti, Pannello::Tastierino, Pannello::Comandi,
            Pannello::Contanti};
}

const QList<Comando>& tuttiIComandi()
{
    static const QList<Comando> elenco{
        {QStringLiteral("contanti"), QStringLiteral("Contanti"), QKeySequence(Qt::Key_F5)},
        {QStringLiteral("carta"), QStringLiteral("Carta / Bancomat"), QKeySequence(Qt::Key_F6)},
        {QStringLiteral("bancomat"), QStringLiteral("Bancomat"), QKeySequence(Qt::Key_F7)},
        {QStringLiteral("altri_pagamenti"), QStringLiteral("Altri pagamenti"), QKeySequence()},
        {QStringLiteral("articolo_libero"), QStringLiteral("Articolo libero"), QKeySequence(Qt::Key_F2)},
        {QStringLiteral("quantita"), QStringLiteral("Quantità riga"), QKeySequence(Qt::Key_F9)},
        {QStringLiteral("sconto"), QStringLiteral("Sconto"), QKeySequence(Qt::Key_F3)},
        {QStringLiteral("storna"), QStringLiteral("Storna riga"), QKeySequence(Qt::Key_F4)},
        {QStringLiteral("annulla"), QStringLiteral("Annulla scontrino"), QKeySequence(Qt::Key_F8)},
        {QStringLiteral("chiusura_z"), QStringLiteral("Chiusura Z"), QKeySequence(Qt::Key_F10)},
        {QStringLiteral("cassetto"), QStringLiteral("Apri cassetto"), QKeySequence()},
        {QStringLiteral("operatore"), QStringLiteral("Operatore"), QKeySequence(Qt::Key_F1)},
        // Pagina con i comandi tolti dallo schermo (quelli usati di rado: chiusura Z, operatore...)
        {QStringLiteral("altro"), QStringLiteral("Altro…"), QKeySequence()},
    };
    return elenco;
}

std::optional<Comando> comando(const QString& chiave)
{
    for (const auto& c : tuttiIComandi())
        if (c.chiave == chiave)
            return c;
    return std::nullopt;
}

const QList<AzioneCassa>& azioniCassa()
{
    auto a = [](const char* chiave, const QString& nome, const QString& scritta, const char* icona, const char* colore = "") {
        return AzioneCassa{QLatin1String(chiave), nome, scritta, QLatin1String(icona), QLatin1String(colore)};
    };
    static const QList<AzioneCassa> elenco{
        a("contanti", QStringLiteral("Contanti"), QStringLiteral("Contanti"), "contanti", "verde"),
        a("carta", QStringLiteral("Carta / Bancomat"), QStringLiteral("Carta / Bancomat"), "carta", "blu"),
        a("non_riscosso", QStringLiteral("Non riscosso"), QStringLiteral("Non riscosso"), "pagamenti"),
        a("reso", QStringLiteral("Reso / cambio merce"), QStringLiteral("Reso / cambio"), "resi"),
        a("annulla", QStringLiteral("Annulla lo scontrino in corso"), QStringLiteral("Annulla"), "annulla", "rosso"),
        a("sconto", QStringLiteral("Sconto"), QStringLiteral("Sconto"), "sconto"),
        a("quantita", QStringLiteral("Quantità della riga"), QStringLiteral("Quantità"), "quantita"),
        a("storna", QStringLiteral("Storna la riga"), QStringLiteral("Storna riga"), "storna"),
        a("articolo_libero", QStringLiteral("Articolo libero"), QStringLiteral("Articolo libero"), "articolo_libero"),
        a("cerca", QStringLiteral("Cerca articolo"), QStringLiteral("Cerca articolo"), "cerca"),
        a("verifica_prezzo", QStringLiteral("Verifica prezzo"), QStringLiteral("Verifica prezzo"), "verifica_prezzo"),
        a("shopper", QStringLiteral("Shopper"), QStringLiteral("Shopper"), "shopper"),
        a("codice_fiscale", QStringLiteral("Codice fiscale del cliente"), QStringLiteral("Codice fiscale"), "codice_fiscale"),
        a("lotteria", QStringLiteral("Codice lotteria"), QStringLiteral("Codice lotteria"), "promozioni"),
        a("fattura_ultimo", QStringLiteral("Fattura dell'ultimo scontrino"), QStringLiteral("Fattura ultimo"), "fatture"),
        a("fattura_altro", QStringLiteral("Fattura di un altro scontrino"), QStringLiteral("Fattura altro"), "fatture"),
        a("cassetto", QStringLiteral("Apri cassetto"), QStringLiteral("Apri cassetto"), "cassetto"),
        a("fondo_cassa", QStringLiteral("Fondo cassa"), QStringLiteral("Fondo cassa"), "contanti"),
        a("prelievo", QStringLiteral("Prelievo"), QStringLiteral("Prelievo"), "cassetto"),
        a("rapporto_cassa", QStringLiteral("Rapporto di cassa"), QStringLiteral("Rapporto di cassa"), "elenco"),
        a("ristampa", QStringLiteral("Ristampa l'ultimo scontrino"), QStringLiteral("Ristampa ultimo"), "ristampa"),
        a("operatore", QStringLiteral("Cambia operatore"), QStringLiteral("Cambia operatore"), "operatore"),
        a("chiusura_z", QStringLiteral("Chiusura Z"), QStringLiteral("Chiusura Z"), "chiusure", "arancio"),
        a("aspetto", QStringLiteral("Stile e aspetto"), QStringLiteral("Stile e aspetto"), "aspetto"),
        a("guida", QStringLiteral("Guida dei tasti"), QStringLiteral("Guida dei tasti"), "elenco"),
    };
    return elenco;
}

std::optional<AzioneCassa> azioneCassa(const QString& chiave)
{
    for (const auto& a : azioniCassa())
        if (a.chiave == chiave)
            return a;
    return std::nullopt;
}

QString TastoPagina::testo() const
{
    if (!scritta.trimmed().isEmpty())
        return scritta.trimmed();
    switch (tipo) {
    case Tipo::Azione: {
        const auto a = azioneCassa(valore);
        return a ? a->scritta : valore;
    }
    case Tipo::Reparto:
        if (const auto iva = ivaReparto())
            return QStringLiteral("Reparto %1%").arg(QString::number(*iva / 100.0).replace(QLatin1Char('.'), QLatin1Char(',')));
        return QStringLiteral("Reparto %1").arg(valore);
    case Tipo::Banconota: return QStringLiteral("€ %1").arg(valore.toInt() / 100);
    case Tipo::Articolo: break;
    }
    return valore;
}

std::optional<int> TastoPagina::ivaReparto() const
{
    bool numero = false;
    const int bp = tipo == Tipo::Reparto && valore.startsWith(QLatin1String("iva")) ? valore.mid(3).toInt(&numero) : 0;
    return numero ? std::optional<int>(bp) : std::nullopt;
}

QString TastoPagina::iconaMostrata() const
{
    if (icona == QLatin1String(senzaIcona))
        return {};
    if (!icona.isEmpty())
        return icona;
    switch (tipo) {
    case Tipo::Azione: {
        const auto a = azioneCassa(valore);
        return a ? a->icona : QString();
    }
    case Tipo::Articolo: return QStringLiteral("articoli");
    case Tipo::Reparto: return QStringLiteral("articolo_libero");
    case Tipo::Banconota: return QStringLiteral("contanti");
    }
    return {};
}

const QList<IconaTasto>& iconeTasti()
{
    static const QList<IconaTasto> elenco{
        {QStringLiteral("contanti"), QStringLiteral("Contanti")},
        {QStringLiteral("carta"), QStringLiteral("Carta")},
        {QStringLiteral("bancomat"), QStringLiteral("Bancomat")},
        {QStringLiteral("pagamenti"), QStringLiteral("Pagamenti")},
        {QStringLiteral("cassetto"), QStringLiteral("Cassetto")},
        {QStringLiteral("cassa"), QStringLiteral("Cassa")},
        {QStringLiteral("articolo_libero"), QStringLiteral("Articolo libero")},
        {QStringLiteral("articoli"), QStringLiteral("Articolo")},
        {QStringLiteral("shopper"), QStringLiteral("Shopper")},
        {QStringLiteral("magazzino"), QStringLiteral("Scatola")},
        {QStringLiteral("etichette"), QStringLiteral("Codice a barre")},
        {QStringLiteral("verifica_prezzo"), QStringLiteral("Verifica prezzo")},
        {QStringLiteral("sconto"), QStringLiteral("Sconto")},
        {QStringLiteral("aggiorna"), QStringLiteral("Aggiorna")},
        {QStringLiteral("quantita"), QStringLiteral("Quantità")},
        {QStringLiteral("storna"), QStringLiteral("Storna")},
        {QStringLiteral("annulla"), QStringLiteral("Annulla")},
        {QStringLiteral("resi"), QStringLiteral("Reso")},
        {QStringLiteral("cerca"), QStringLiteral("Cerca")},
        {QStringLiteral("codice_fiscale"), QStringLiteral("Tessera")},
        {QStringLiteral("clienti"), QStringLiteral("Cliente")},
        {QStringLiteral("operatori"), QStringLiteral("Persone")},
        {QStringLiteral("salva"), QStringLiteral("Salva")},
        {QStringLiteral("vendite"), QStringLiteral("Scontrino")},
        {QStringLiteral("fatture"), QStringLiteral("Fattura")},
        {QStringLiteral("ristampa"), QStringLiteral("Stampante")},
        {QStringLiteral("chiusure"), QStringLiteral("Chiusura")},
        {QStringLiteral("elenco"), QStringLiteral("Elenco")},
        {QStringLiteral("storico"), QStringLiteral("Orologio")},
        {QStringLiteral("cruscotto"), QStringLiteral("Grafico")},
        {QStringLiteral("negozio"), QStringLiteral("Negozio")},
        {QStringLiteral("fornitori"), QStringLiteral("Furgone")},
        {QStringLiteral("palmare"), QStringLiteral("Telefono")},
        {QStringLiteral("aspetto"), QStringLiteral("Aspetto")},
        {QStringLiteral("impostazioni"), QStringLiteral("Impostazioni")},
        {QStringLiteral("spunta"), QStringLiteral("Spunta")},
        {QStringLiteral("piu"), QStringLiteral("Più")},
        {QStringLiteral("modifica"), QStringLiteral("Matita")},
        {QStringLiteral("attenzione"), QStringLiteral("Attenzione")},
        {QStringLiteral("chiave"), QStringLiteral("Chiave")},
    };
    return elenco;
}

int PaginaCassa::colonne() const
{
    if (perRiga >= 2)
        return std::min(perRiga, 4);
    return tasti.size() <= 4 ? 2 : tasti.size() <= 9 ? 3 : 4;
}

namespace {

TastoPagina funzione(const char* chiave, const char* colore = "", const QString& scritta = {})
{
    return {TastoPagina::Tipo::Azione, QLatin1String(chiave), scritta, QLatin1String(colore), {}};
}

// Con l'aliquota e non col numero: quello cambia da un registratore all'altro, e un numero sbagliato
// batterebbe un'altra IVA
TastoPagina repartoIva(int puntiBase)
{
    return {TastoPagina::Tipo::Reparto, QStringLiteral("iva%1").arg(puntiBase), {}, QStringLiteral("arancio"), {}};
}

} // namespace

// Disposizione scelta in negozio (31/12/2026)
QList<TastoPagina> tastiDelProgramma(const QString& chiave)
{
    if (chiave == QLatin1String("pagamenti"))   // i reparti in colonna a destra
        return {funzione("contanti", "verde"), funzione("carta", "blu"), repartoIva(2200),
                funzione("reso"), funzione("codice_fiscale"), repartoIva(1000),
                funzione("sconto"), funzione("annulla", "rosso"), repartoIva(500)};
    if (chiave == QLatin1String("scontrino"))
        return {funzione("codice_fiscale", "blu"), funzione("ristampa", "grigio"), funzione("sconto", "verde"),
                funzione("articolo_libero"), funzione("verifica_prezzo"), funzione("lotteria", "arancio")};
    if (chiave == QLatin1String("cassa"))
        return {funzione("fondo_cassa", "verde"), funzione("prelievo"), funzione("rapporto_cassa"),
                funzione("operatore"), funzione("chiusura_z", "rosso")};
    if (chiave == QLatin1String("fattura"))
        return {funzione("fattura_ultimo", "verde", QStringLiteral("Fattura ultimo scontrino")), funzione("fattura_altro")};
    if (chiave == QLatin1String("sistema"))
        return {funzione("aspetto"), funzione("guida")};
    return {};
}

const QList<QColor>& coloriLinguetta()
{
    static const QList<QColor> elenco{{0xe5, 0x39, 0x35}, {0xfb, 0x8c, 0x00}, {0xf2, 0xb7, 0x05}, {0x43, 0xa0, 0x47},
                                      {0x00, 0xac, 0xc1}, {0x1e, 0x88, 0xe5}, {0x8e, 0x44, 0xad}, {0xd8, 0x1b, 0x60}};
    return elenco;
}

QList<PaginaCassa> AspettoCassa::paginePredefinite()
{
    const auto& c = coloriLinguetta();
    QList<PaginaCassa> l{{QStringLiteral("pagamenti"), QStringLiteral("Menù"), c[0]},
                         {QStringLiteral("reparti"), QStringLiteral("Reparti e articoli"), c[1], false, false},
                         {QStringLiteral("mia_1"), QStringLiteral("Altri Pagamenti"), c[7]},
                         {QStringLiteral("scontrino"), QStringLiteral("SCONTRINO"), c[2]},
                         {QStringLiteral("cassa"), QStringLiteral("CASSA"), c[5], true, true, 2},
                         {QStringLiteral("fattura"), QStringLiteral("FATTURA"), c[3], true},
                         {QStringLiteral("sistema"), QStringLiteral("SISTEMA"), c[6], true}};
    for (auto& p : l)
        p.tasti = p.delProgramma() ? tastiDelProgramma(p.chiave)
                                   : QList{funzione("contanti", "verde"), funzione("carta", "blu"), funzione("non_riscosso")};
    return l;
}

QString AspettoCassa::chiaveNuova() const
{
    for (int n = 1;; ++n) {
        const QString k = QStringLiteral("mia_%1").arg(n);
        if (std::none_of(pagine.cbegin(), pagine.cend(), [&](const PaginaCassa& p) { return p.chiave == k; }))
            return k;
    }
}

QList<PostoPannello> AspettoCassa::disposizionePredefinita()
{
    // Come la cassa è sempre stata: scontrino a sinistra, tasti al centro, comandi a destra.
    // I contanti fissi si accendono dalla personalizzazione (al centro, al posto del tastierino).
    return {{Pannello::Scontrino, 0, true},  {Pannello::Giornale, 0, true},  {Pannello::Tasti, 1, true},
            {Pannello::Tastierino, 1, true}, {Pannello::Contanti, 1, false}, {Pannello::Comandi, 2, true}};
}

QStringList AspettoCassa::comandiPredefiniti()
{
    // Sullo schermo quelli di ogni scontrino; quantità e storno sono anche sulla riga (✕).
    // Chiusura Z, cassetto, operatore e gli altri comandi stanno nella fila sotto le righe dello
    // scontrino (Cassa…, Apri cassetto, Operatore) e sui tasti F.
    // Un solo tasto per carta e bancomat: lo distingue il POS, per il registratore sono entrambi
    // pagamento elettronico (codice 3). "Bancomat" resta fra i comandi aggiungibili.
    return {QStringLiteral("contanti"), QStringLiteral("carta"),
            QStringLiteral("altri_pagamenti"), QStringLiteral("articolo_libero"), QStringLiteral("sconto"),
            QStringLiteral("annulla")};
}

QString AspettoCassa::nomePagina(const TastoRapido& t)
{
    return t.pagina.trimmed().isEmpty() ? QStringLiteral("Rapidi") : t.pagina.trimmed();
}

QStringList AspettoCassa::pagineRapidi() const
{
    QStringList p;
    for (const auto& t : tastiRapidi)
        if (const QString n = nomePagina(t); !p.contains(n, Qt::CaseInsensitive))
            p << n;
    return p;
}

QList<int> AspettoCassa::tastiDellaPagina(const QString& pagina) const
{
    QList<int> indici;
    for (int i = 0; i < tastiRapidi.size(); ++i)
        if (nomePagina(tastiRapidi[i]).compare(pagina, Qt::CaseInsensitive) == 0)
            indici << i;
    return indici;
}

bool AspettoCassa::mostrato(Pannello p) const
{
    for (const auto& x : pannelli)
        if (x.pannello == p)
            return x.visibile;
    return false;
}

void AspettoCassa::mostra(Pannello p, bool visibile)
{
    for (auto& x : pannelli)
        if (x.pannello == p)
            x.visibile = visibile || p == Pannello::Scontrino;
}

int AspettoCassa::colonna(Pannello p) const
{
    for (const auto& x : pannelli)
        if (x.pannello == p)
            return x.colonna;
    return 0;
}

void AspettoCassa::spostaInColonna(Pannello p, int c)
{
    for (int i = 0; i < pannelli.size(); ++i) {
        if (pannelli[i].pannello != p)
            continue;
        auto x = pannelli.takeAt(i);
        x.colonna = std::clamp(c, 0, numeroColonne - 1);
        pannelli.append(x);
        return;
    }
}

void AspettoCassa::specchia()
{
    for (auto& x : pannelli)
        x.colonna = numeroColonne - 1 - x.colonna;
    std::reverse(larghezze.begin(), larghezze.end());
}

QList<int> AspettoCassa::tagliPredefiniti()
{
    return {10000, 5000, 2000, 1000, 500, 200, 100, 50, 20, 10, 5, 2, 1};
}

void AspettoCassa::spostaPannello(Pannello p, int c, int posizione)
{
    c = std::clamp(c, 0, numeroColonne - 1);
    PostoPannello posto{p, c, true};
    for (int i = 0; i < pannelli.size(); ++i)
        if (pannelli[i].pannello == p) {
            pannelli.removeAt(i);
            break;
        }
    // Davanti al pannello visibile numero "posizione" della colonna; oltre l'ultimo, dopo di lui
    int visti = 0;
    int dopoUltimo = -1;
    for (int i = 0; i < pannelli.size(); ++i) {
        if (pannelli[i].colonna != c)
            continue;
        if (pannelli[i].visibile && visti++ == posizione) {
            pannelli.insert(i, posto);
            return;
        }
        dopoUltimo = i + 1;
    }
    if (dopoUltimo < 0)
        pannelli.append(posto);
    else
        pannelli.insert(dopoUltimo, posto);
}

void AspettoCassa::spostaComando(const QString& chiave, int posizione)
{
    if (!comando(chiave))
        return;
    comandi.removeAll(chiave);
    comandi.insert(std::clamp(posizione, 0, int(comandi.size())), chiave);
}

void AspettoCassa::togliComando(const QString& chiave)
{
    comandi.removeAll(chiave);
}

void AspettoCassa::spostaTaglio(int centesimi, int posizione)
{
    if (!tagliPredefiniti().contains(centesimi))
        return;
    tagliContanti.removeAll(centesimi);
    tagliContanti.insert(std::clamp(posizione, 0, int(tagliContanti.size())), centesimi);
}

void AspettoCassa::togliTaglio(int centesimi)
{
    tagliContanti.removeAll(centesimi);
}

void AspettoCassa::spostaTastoRapido(int da, int a)
{
    if (da < 0 || da >= tastiRapidi.size() || a < 0 || a >= tastiRapidi.size() || da == a)
        return;
    tastiRapidi.move(da, a);
}

void AspettoCassa::larghezzeDaPixel(const std::array<int, numeroColonne>& pixel)
{
    int totale = 0;
    for (const int p : pixel)
        totale += std::max(0, p);
    if (totale <= 0)
        return;
    // Proporzioni su 12: una colonna con qualcosa dentro ha almeno 1
    for (int c = 0; c < numeroColonne; ++c)
        larghezze[c] = pixel[c] > 0 ? std::max(1, (pixel[c] * 12 + totale / 2) / totale) : 0;
}

void AspettoCassa::normalizza()
{
    QList<PostoPannello> ok;
    for (auto x : pannelli) {
        if (std::any_of(ok.cbegin(), ok.cend(), [&](const PostoPannello& y) { return y.pannello == x.pannello; }))
            continue;
        x.colonna = std::clamp(x.colonna, 0, numeroColonne - 1);
        ok << x;
    }
    // Pannelli mancanti (file di una versione precedente): dove stanno di solito
    for (const auto& d : disposizionePredefinita())
        if (std::none_of(ok.cbegin(), ok.cend(), [&](const PostoPannello& y) { return y.pannello == d.pannello; }))
            ok << d;
    pannelli = ok;
    mostra(Pannello::Scontrino, true);   // il campo del lettore non si può togliere
    for (auto& l : larghezze)
        l = std::clamp(l, 0, 20);
    QStringList c;
    for (const auto& k : comandi)
        if (comando(k) && !c.contains(k))
            c << k;
    comandi = c;
    QList<int> t;
    for (const int x : std::as_const(tagliContanti))
        if (tagliPredefiniti().contains(x) && !t.contains(x))
            t << x;
    // Banconote (da 5 €) e monete stanno in due griglie: prima le une, poi le altre, ognuna nel suo ordine
    std::stable_partition(t.begin(), t.end(), [](int x) { return x >= 500; });
    tagliContanti = t;
    // Linguette: ognuna una volta, quelle del programma ci sono sempre (al limite nascoste)
    QList<PaginaCassa> l;
    auto presente = [&l](const QString& chiave) {
        return std::any_of(l.cbegin(), l.cend(), [&](const PaginaCassa& x) { return x.chiave == chiave; });
    };
    const auto iniziali = paginePredefinite();
    for (auto x : std::as_const(pagine)) {
        const auto iniziale = std::find_if(iniziali.cbegin(), iniziali.cend(), [&](const PaginaCassa& y) { return y.chiave == x.chiave; });
        if (x.chiave.isEmpty() || presente(x.chiave) || (x.delProgramma() && iniziale == iniziali.cend()))
            continue;
        x.nome = x.nome.simplified().left(20);
        if (x.nome.isEmpty())
            x.nome = x.delProgramma() ? iniziale->nome : QStringLiteral("Nuova");
        if (!x.colore.isValid())
            x.colore = x.delProgramma() ? iniziale->colore : coloriLinguetta().first();
        if (!x.tastiModificabili())
            x.tasti.clear();
        x.tasti.removeIf([](const TastoPagina& t) {
            return t.valore.isEmpty() || (t.tipo == TastoPagina::Tipo::Azione && !azioneCassa(t.valore));
        });
        if (x.tasti.size() > massimoTastiPagina)
            x.tasti.resize(massimoTastiPagina);
        // File di prima dei tasti modificabili, o tolti tutti: tornano quelli di partenza
        if (x.delProgramma() && x.tasti.isEmpty()) {
            x.tasti = iniziale->tasti;
            x.perRiga = iniziale->perRiga;
        }
        if (x.perRiga < 2 || x.perRiga > 4)
            x.perRiga = 0;
        l << x;
    }
    for (const auto& x : iniziali)
        if (x.delProgramma() && !presente(x.chiave))   // quella dell'utente, tolta, non torna
            l << x;
    // Troppe non stanno sullo schermo: le ultime si nascondono (prima quelle dell'utente restano com'erano)
    int alto = 0, lato = 0;
    for (auto& x : l)
        if (x.visibile && (x.lato ? ++lato > massimoDiLato : ++alto > massimoInAlto))
            x.visibile = false;
    // Senza un tasto Contanti in vista non si chiude lo scontrino: torna nella pagina Pagamenti
    const auto haContanti = [](const PaginaCassa& x) {
        return std::any_of(x.tasti.cbegin(), x.tasti.cend(), [](const TastoPagina& t) {
            return t.tipo == TastoPagina::Tipo::Azione && t.valore == QLatin1String("contanti");
        });
    };
    if (std::none_of(l.cbegin(), l.cend(), [&](const PaginaCassa& x) { return x.visibile && haContanti(x); })) {
        const auto paga = std::find_if(l.begin(), l.end(), [](const PaginaCassa& x) { return x.chiave == QLatin1String("pagamenti"); });
        // Se i posti dal suo lato sono finiti, lo lascia l'ultima
        const auto dalSuoLato = [&](const PaginaCassa& x) { return x.visibile && x.lato == paga->lato; };
        if (!haContanti(*paga)) {
            if (paga->tasti.size() >= massimoTastiPagina)
                paga->tasti.removeLast();
            paga->tasti.prepend(tastiDelProgramma(paga->chiave).first());
        }
        if (!paga->visibile && std::count_if(l.cbegin(), l.cend(), dalSuoLato) >= (paga->lato ? massimoDiLato : massimoInAlto))
            std::find_if(l.rbegin(), l.rend(), dalSuoLato)->visibile = false;
        paga->visibile = true;
    }
    // Prima quelle in alto, poi quelle di lato
    std::stable_partition(l.begin(), l.end(), [](const PaginaCassa& x) { return !x.lato; });
    pagine = l;
    colonneComandi = std::clamp(colonneComandi, 1, 3);
    colonneTasti = std::clamp(colonneTasti, 1, 4);
    pulisciEmesso = std::clamp(pulisciEmesso, 0, 120);
}

QList<TastoRapido> AspettoCassa::predefiniti()
{
    return {
        {QStringLiteral("Shopper 0,10"), QStringLiteral("8000000000002"), QStringLiteral("verde"), Money::fromCents(10)},
    };
}

int AspettoCassa::tastoShopper() const
{
    for (int i = 0; i < tastiRapidi.size(); ++i)
        if (tastiRapidi[i].etichetta.startsWith(QLatin1String("shopper"), Qt::CaseInsensitive))
            return i;
    return -1;
}

AspettoCassa AspettoCassa::carica(const QString& file)
{
    QSettings s(file, QSettings::IniFormat);
    AspettoCassa a;
    s.beginGroup(QStringLiteral("aspetto"));
    a.tema = temaDaChiave(s.value("tema").toString(), a.tema);
    a.schermata = s.value("schermata").toString() == QLatin1String("colonne") ? Schermata::Colonne : Schermata::Linguette;
    a.testo = testoDa(s.value("testo", 100).toInt());
    if (s.contains("pannelli")) {
        a.pannelli.clear();
        // "scontrino@0,giornale@0,-contanti@1": colonna dopo la @, "-" davanti = nascosto
        for (QString voce : s.value("pannelli").toString().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            voce = voce.trimmed();
            const bool nascosto = voce.startsWith(QLatin1Char('-'));
            const auto parti = voce.mid(nascosto ? 1 : 0).split(QLatin1Char('@'));
            for (const auto p : tuttiIPannelli())
                if (chiavePannello(p) == parti.value(0))
                    a.pannelli << PostoPannello{p, parti.value(1).toInt(), !nascosto};
        }
    } else {
        // File delle versioni precedenti: tastierino a sinistra, tastierino e giornale nascondibili
        a.mostra(Pannello::Tastierino, s.value("mostra_tastierino", true).toBool());
        a.mostra(Pannello::Giornale, s.value("mostra_giornale", true).toBool());
        if (s.value("tastierino_a_sinistra", false).toBool())
            a.specchia();
    }
    if (const auto l = s.value("larghezze").toString().split(QLatin1Char(',')); l.size() == numeroColonne)
        for (int i = 0; i < numeroColonne; ++i)
            a.larghezze[i] = l[i].trimmed().toInt();
    if (s.contains("comandi")) {
        a.comandi = s.value("comandi").toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
        // File di prima della fila sotto lo scontrino: chiusura Z, operatore e "Altro…" passano
        // lì e la colonna dei comandi si accorcia (una volta sola: poi vale la scelta salvata)
        if (s.value("versione_comandi", 1).toInt() < 2)
            for (const char* k : {"chiusura_z", "operatore", "altro", "cassetto"})
                a.comandi.removeAll(QLatin1String(k));
    }
    a.colonneComandi = s.value("colonne_comandi", a.colonneComandi).toInt();
    a.colonneTasti = s.value("colonne_tasti", a.colonneTasti).toInt();
    a.colonnaPrezzo = s.value("colonna_prezzo", true).toBool();
    a.colonnaSconto = s.value("colonna_sconto", true).toBool();
    if (s.contains("tagli_contanti")) {
        a.tagliContanti.clear();
        for (const auto& n : s.value("tagli_contanti").toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
            a.tagliContanti << n.trimmed().toInt();
    }
    a.schermoCliente = s.value("schermo_cliente", false).toBool();
    a.bloccoMinuti = std::clamp(s.value("blocco_minuti", 0).toInt(), 0, 240);
    a.pulisciEmesso = s.value("pulisci_scontrino_secondi", a.pulisciEmesso).toInt();
    a.messaggioCliente = s.value("messaggio_cliente", a.messaggioCliente).toString();
    for (const auto& n : s.value("reparti").toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (const int r = n.trimmed().toInt(); r > 0 && !a.reparti.contains(r))
            a.reparti << r;
    // Senza la chiave (prima installazione) restano gli shopper; con 0 tasti si rispetta la scelta
    if (s.contains("tasti_rapidi/size")) {
        a.tastiRapidi.clear();
        const int n = s.beginReadArray(QStringLiteral("tasti_rapidi"));
        for (int i = 0; i < n && a.tastiRapidi.size() < massimoTastiRapidi; ++i) {
            s.setArrayIndex(i);
            TastoRapido t;
            t.etichetta = s.value("etichetta").toString().trimmed();
            t.codice = s.value("codice").toString().trimmed();
            t.colore = s.value("colore", t.colore).toString();
            if (const auto p = s.value("prezzo_se_manca"); p.isValid() && p.toLongLong() > 0)
                t.prezzoSeManca = Money::fromCents(p.toLongLong());
            t.pagina = s.value("pagina").toString().trimmed();
            // Al massimo 12 tasti per pagina e 8 pagine: gli altri non stanno sullo schermo
            const auto pagine = a.pagineRapidi();
            const bool nuova = !pagine.contains(nomePagina(t), Qt::CaseInsensitive);
            if (!t.codice.isEmpty() && (nuova ? pagine.size() < massimoPagine
                                              : a.tastiDellaPagina(nomePagina(t)).size() < massimoTastiPerPagina))
                a.tastiRapidi << t;
        }
        s.endArray();
        // Lo shopper da 0,05 non si vende più: tolto una volta dai tasti già salvati (chi lo rimette lo tiene)
        if (s.value("versione_tasti", 1).toInt() < 2)
            a.tastiRapidi.removeIf([](const TastoRapido& t) {
                return t.codice == QLatin1String("8000000000001") && t.etichetta == QLatin1String("Shopper 0,05");
            });
    }
    if (s.contains("linguette/size")) {
        a.pagine.clear();
        const int n = s.beginReadArray(QStringLiteral("linguette"));
        for (int i = 0; i < n; ++i) {
            s.setArrayIndex(i);
            PaginaCassa p;
            p.chiave = s.value("chiave").toString();
            p.nome = s.value("nome").toString();
            p.colore = QColor::fromString(s.value("colore").toString());
            p.lato = s.value("lato", false).toBool();
            p.visibile = s.value("visibile", true).toBool();
            p.perRiga = s.value("per_riga", 0).toInt();
            const int quanti = s.beginReadArray(QStringLiteral("tasti"));
            for (int j = 0; j < quanti; ++j) {
                s.setArrayIndex(j);
                const int tipo = int(kTipiTasto.indexOf(s.value("tipo").toString()));
                if (tipo >= 0)
                    p.tasti << TastoPagina{TastoPagina::Tipo(tipo), s.value("valore").toString(), s.value("scritta").toString(),
                                           s.value("colore").toString(), s.value("icona").toString()};
            }
            s.endArray();
            a.pagine << p;
        }
        s.endArray();
    }
    s.endGroup();
    a.normalizza();
    return a;
}

void AspettoCassa::salva(const QString& file) const
{
    QSettings s(file, QSettings::IniFormat);
    s.beginGroup(QStringLiteral("aspetto"));
    s.setValue("tema", chiaveTema(tema));
    s.setValue("schermata", schermata == Schermata::Colonne ? QStringLiteral("colonne") : QStringLiteral("linguette"));
    s.setValue("versione_tasti", 2);
    s.setValue("testo", scala());
    // Le chiavi delle versioni precedenti si tolgono: ora vale "pannelli"
    for (const char* vecchia : {"tastierino_a_sinistra", "mostra_tastierino", "mostra_giornale"})
        s.remove(QLatin1String(vecchia));
    QStringList p;
    for (const auto& x : pannelli)
        p << QStringLiteral("%1%2@%3").arg(x.visibile ? QString() : QStringLiteral("-"), chiavePannello(x.pannello)).arg(x.colonna);
    s.setValue("pannelli", p.join(QLatin1Char(',')));
    s.setValue("larghezze", QStringLiteral("%1,%2,%3").arg(larghezze[0]).arg(larghezze[1]).arg(larghezze[2]));
    s.setValue("comandi", comandi.join(QLatin1Char(',')));
    s.setValue("versione_comandi", 2);
    s.setValue("colonne_comandi", colonneComandi);
    s.setValue("colonne_tasti", colonneTasti);
    s.setValue("colonna_prezzo", colonnaPrezzo);
    s.setValue("colonna_sconto", colonnaSconto);
    QStringList t;
    for (const int x : tagliContanti)
        t << QString::number(x);
    s.setValue("tagli_contanti", t.join(QLatin1Char(',')));
    s.setValue("schermo_cliente", schermoCliente);
    s.setValue("blocco_minuti", bloccoMinuti);
    s.setValue("pulisci_scontrino_secondi", pulisciEmesso);
    s.setValue("messaggio_cliente", messaggioCliente);
    QStringList r;
    for (const int n : reparti)
        r << QString::number(n);
    s.setValue("reparti", r.join(QLatin1Char(',')));
    s.remove(QStringLiteral("tasti_rapidi"));
    s.beginWriteArray(QStringLiteral("tasti_rapidi"), int(tastiRapidi.size()));
    for (int i = 0; i < tastiRapidi.size(); ++i) {
        const auto& t = tastiRapidi[i];
        s.setArrayIndex(i);
        s.setValue("etichetta", t.etichetta);
        s.setValue("codice", t.codice);
        s.setValue("colore", t.colore);
        s.setValue("prezzo_se_manca", t.prezzoSeManca ? QVariant(qint64(t.prezzoSeManca->cents())) : QVariant());
        s.setValue("pagina", t.pagina);
    }
    s.endArray();
    s.remove(QStringLiteral("linguette"));
    if (pagine != paginePredefinite()) {   // non toccate: valgono quelle del programma, anche le prossime
        s.beginWriteArray(QStringLiteral("linguette"), int(pagine.size()));
        for (int i = 0; i < pagine.size(); ++i) {
            const auto& p = pagine[i];
            s.setArrayIndex(i);
            s.setValue("chiave", p.chiave);
            s.setValue("nome", p.nome);
            s.setValue("colore", p.colore.name());
            s.setValue("lato", p.lato);
            s.setValue("visibile", p.visibile);
            s.setValue("per_riga", p.perRiga);
            s.beginWriteArray(QStringLiteral("tasti"), int(p.tasti.size()));
            for (int j = 0; j < p.tasti.size(); ++j) {
                s.setArrayIndex(j);
                s.setValue("tipo", kTipiTasto.value(int(p.tasti[j].tipo)));
                s.setValue("valore", p.tasti[j].valore);
                s.setValue("scritta", p.tasti[j].scritta);
                s.setValue("colore", p.tasti[j].colore);
                s.setValue("icona", p.tasti[j].icona);
            }
            s.endArray();
        }
        s.endArray();
    }
    s.endGroup();
}

void applicaTema(AspettoCassa::Tema tema)
{
    // Stesso stile della gestione (src/ui/stile): palette e foglio di stile del tema scelto
    applicaStile(tema);
}

} // namespace mdr
