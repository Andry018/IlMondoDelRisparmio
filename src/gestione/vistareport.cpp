#include "vistareport.h"

#include <QRegularExpression>

#include "comune.h"
#include "confrontoanni.h"
#include "guadagnovendite.h"
#include "merceferma.h"
#include "riepilogocommercialista.h"
#include "vistacruscotto.h"
#include "core/modelli.h"
#include "tabellaserver.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace mdr {

namespace {

QString nomeTipoPagamento(const QString& codice)
{
    static const QMap<QString, QString> nomi = {
        {"contanti", "Contanti"}, {"carta", "Carta"}, {"bancomat", "Bancomat"}, {"satispay", "Satispay"},
        {"buono_pasto", "Buono pasto"}, {"non_riscosso", "Non riscosso"}};
    return nomi.value(codice, codice);
}

// Somma le righe giornaliere per chiave (es. reparto+aliquota), sommando i campi indicati.
QJsonArray somma(const QJsonArray& righe, const QStringList& chiavi, const QStringList& campi)
{
    QMap<QString, QJsonObject> gruppi;
    QStringList ordine;
    for (const auto& v : righe) {
        const auto r = v.toObject();
        QStringList k;
        for (const auto& c : chiavi)
            k << r.value(c).toVariant().toString();
        const QString chiave = k.join(QLatin1Char('|'));
        if (!gruppi.contains(chiave)) {
            QJsonObject g;
            for (const auto& c : chiavi)
                g.insert(c, r.value(c));
            for (const auto& c : campi)
                g.insert(c, 0);
            for (auto it = r.constBegin(); it != r.constEnd(); ++it)
                if (!g.contains(it.key()) && it.key() != QLatin1String("giorno"))
                    g.insert(it.key(), it.value());
            gruppi.insert(chiave, g);
            ordine << chiave;
        }
        auto& g = gruppi[chiave];
        for (const auto& c : campi)
            g[c] = g.value(c).toInteger() + r.value(c).toInteger();
    }
    QJsonArray out;
    for (const auto& k : ordine)
        out.append(gruppi.value(k));
    return out;
}

} // namespace

VistaReport::VistaReport(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* tutto = new QVBoxLayout(this);
    m_sopra = new QWidget(this);
    auto* layout = new QVBoxLayout(m_sopra);
    layout->setContentsMargins(0, 0, 0, 0);
    tutto->addWidget(m_sopra);
    auto* barra = new QHBoxLayout;
    barra->addWidget(new QLabel(QStringLiteral("Dal"), this));
    m_dal = new QDateEdit(this);
    m_al = new QDateEdit(this);
    for (auto* d : {m_dal, m_al}) {
        d->setCalendarPopup(true);
        d->setDisplayFormat(QStringLiteral("dd/MM/yyyy"));
    }
    barra->addWidget(m_dal);
    barra->addWidget(new QLabel(QStringLiteral("al"), this));
    barra->addWidget(m_al);
    const QDate oggi = QDate::currentDate();
    const QList<QPair<QString, QPair<QDate, QDate>>> scorciatoie = {
        {QStringLiteral("Oggi"), {oggi, oggi}},
        {QStringLiteral("Ieri"), {oggi.addDays(-1), oggi.addDays(-1)}},
        {QStringLiteral("Questo mese"), {QDate(oggi.year(), oggi.month(), 1), oggi}},
        {QStringLiteral("Mese scorso"), {QDate(oggi.year(), oggi.month(), 1).addMonths(-1),
                                         QDate(oggi.year(), oggi.month(), 1).addDays(-1)}},
    };
    for (const auto& [testo, periodo] : scorciatoie) {
        auto* b = new QPushButton(testo, this);
        connect(b, &QPushButton::clicked, this, [this, p = periodo] { impostaPeriodo(p.first, p.second); });
        barra->addWidget(b);
        m_scorciatoie << b;
    }
    m_mesi = new QComboBox(this);
    m_mesi->setObjectName("vendite_mese");
    m_mesi->addItem(QStringLiteral("Tutto l'anno"), 0);
    for (int m = 1; m <= 12; ++m) {
        QString nome = QLocale(QLocale::Italian).standaloneMonthName(m);
        nome[0] = nome[0].toUpper();
        m_mesi->addItem(nome, m);
    }
    m_mesi->hide();
    connect(m_mesi, &QComboBox::activated, this, [this] {
        const int m = m_mesi->currentData().toInt();
        const QDate primo(m_anno, m ? m : 1, 1);
        impostaPeriodo(primo, m ? primo.addMonths(1).addDays(-1) : QDate(m_anno, 12, 31));
    });
    barra->addWidget(m_mesi);
    barra->addStretch();
    auto* commercialista = new QPushButton(QStringLiteral("Per il commercialista…"), this);
    commercialista->setObjectName("pulsante_commercialista");
    commercialista->setToolTip(QStringLiteral("Riepilogo del mese: corrispettivi per aliquota, incassi, chiusure Z, fatture, bollo"));
    connect(commercialista, &QPushButton::clicked, this, [this] {
        DialogoCommercialista d(m_client, this, m_anno ? QDate(m_dal->date().year(), m_dal->date().month(), 1) : QDate());
        d.exec();
    });
    // Per i conti: il periodo mostrato, un foglio per tabella
    barra->addWidget(pulsanteEsporta(this, QStringLiteral("vendite"), [this] {
        FoglioXlsx periodo{QStringLiteral("Periodo"), {QStringLiteral("Dal"), QStringLiteral("Al"), QStringLiteral("Riepilogo")},
                           {{m_dal->date().toString("dd/MM/yyyy"), m_al->date().toString("dd/MM/yyyy"),
                             QString(m_riepilogo->text()).remove(QRegularExpression(QStringLiteral("<[^>]*>")))}}};
        return QList<FoglioXlsx>{periodo, m_incassi->foglio(QStringLiteral("Incassi")),
                                 m_reparti->foglio(QStringLiteral("Reparti e IVA")), m_articoli->foglio(QStringLiteral("Articoli"))};
    }));
    auto* aggiorna = new QPushButton(QStringLiteral("Aggiorna"), this);
    connect(aggiorna, &QPushButton::clicked, this, &VistaReport::aggiorna);
    barra->addWidget(aggiorna);
    layout->addLayout(barra);

    m_riepilogo = new QLabel(this);
    m_riepilogo->setFont(fontGrande(font(), 13, true));
    m_riepilogo->setWordWrap(true);
    // Accanto al riepilogo: con gli altri tasti la prima riga non sta sullo schermo della cassa (1024)
    auto* rigaRiepilogo = new QHBoxLayout;
    rigaRiepilogo->addWidget(m_riepilogo, 1);
    rigaRiepilogo->addWidget(commercialista);
    layout->addLayout(rigaRiepilogo);

    auto* schede = new QTabWidget(this);
    m_incassi = new TabellaServer({
        {"tipo_pagamento", QStringLiteral("Pagamento"), ColonnaServer::Testo,
         [](const QJsonObject& r) { return nomeTipoPagamento(r.value("tipo_pagamento").toString()); }},
        {"terminale_id", QStringLiteral("Terminale")},
        {"numero_vendite", QStringLiteral("Vendite"), ColonnaServer::Intero},
        {"numero_resi", QStringLiteral("Resi"), ColonnaServer::Intero},
        {"importo", QStringLiteral("Incassato €"), ColonnaServer::Euro},
    }, schede);
    m_incassi->setObjectName("incassi");
    m_reparti = new TabellaServer({
        {"numero_reparto", QStringLiteral("Reparto"), ColonnaServer::Intero},
        {"aliquota_bp", QStringLiteral("IVA"), ColonnaServer::Testo,
         [](const QJsonObject& r) {
             const auto natura = r.value("natura").toString();
             return natura.isEmpty() ? testoCampo(r, {"aliquota_bp", {}, ColonnaServer::Aliquota}) : natura;
         }},
        {"quantita", QStringLiteral("Quantità"), ColonnaServer::Quantita},
        {"imponibile", QStringLiteral("Imponibile €"), ColonnaServer::Euro},
        {"imposta", QStringLiteral("IVA €"), ColonnaServer::Euro},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
    }, schede);
    m_articoli = new TabellaServer({
        {"codice", QStringLiteral("Codice")},
        {"descrizione", QStringLiteral("Articolo")},
        {"quantita", QStringLiteral("Quantità"), ColonnaServer::Quantita},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
    }, schede);
    m_articoli->testoVuoto = QStringLiteral("Nessun articolo venduto nel periodo");
    auto* incassi = new QWidget(schede);
    auto* li = new QVBoxLayout(incassi);
    li->setContentsMargins(0, 8, 0, 0);
    m_grafico = new GraficoBarre(incassi);
    m_grafico->setObjectName("vendite_grafico");
    li->addWidget(m_grafico, 1);
    li->addWidget(m_incassi, 1);
    schede->addTab(incassi, QStringLiteral("Incassi"));
    schede->addTab(m_reparti, QStringLiteral("Reparti e IVA"));
    schede->addTab(m_articoli, QStringLiteral("Articoli venduti"));
    // Gli scontrini uno per uno: per ritrovarne uno, o in caso di controllo
    m_scontrini = new TabellaServer({
        {"data_ora", QStringLiteral("Data"), ColonnaServer::DataOra},
        {"tipo", QStringLiteral("Tipo"), ColonnaServer::Testo,
         [](const QJsonObject& r) {
             if (r.value("stato").toString() == QLatin1String("annullata"))
                 return QStringLiteral("Annullato");
             return r.value("tipo").toString() == QLatin1String("reso") ? QStringLiteral("Reso") : QStringLiteral("Vendita");
         }},
        {"rt_numero", QStringLiteral("Scontrino"), ColonnaServer::Testo,
         [](const QJsonObject& r) {
             const int n = r.value("rt_numero").toInt();
             return n ? QStringLiteral("%1-%2").arg(r.value("rt_azzeramento").toInt(), 4, 10, QLatin1Char('0'))
                            .arg(n, 4, 10, QLatin1Char('0'))
                      : QString();
         }},
        {"terminale_id", QStringLiteral("Terminale")},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
    }, schede);
    m_scontrini->setObjectName("scontrini");
    m_scontrini->testoVuoto = QStringLiteral("Nessuno scontrino nel periodo");
    m_scontrini->setToolTip(QStringLiteral("Doppio clic per vedere gli articoli"));
    schede->addTab(m_scontrini, QStringLiteral("Scontrini"));
    connect(m_scontrini, &TabellaServer::attivata, this, &VistaReport::mostraScontrino);
    m_guadagno = new GuadagnoVendite(client, schede);
    schede->addTab(m_guadagno, QStringLiteral("Guadagno"));
    connect(m_guadagno, &GuadagnoVendite::articoloRichiesto, this, &VistaReport::articoloRichiesto);
    m_confronto = new ConfrontoAnni(client, schede);
    schede->addTab(m_confronto, QStringLiteral("Confronto anni"));
    m_ferma = new MerceFerma(client, schede);
    schede->addTab(m_ferma, QStringLiteral("Merce ferma"));
    connect(m_ferma, &MerceFerma::articoloRichiesto, this, &VistaReport::articoloRichiesto);
    m_schede = schede;
    connect(schede, &QTabWidget::currentChanged, this, &VistaReport::linguettaCambiata);
    tutto->addWidget(schede, 1);

    m_dal->setDate(QDate(oggi.year(), oggi.month(), 1));
    m_al->setDate(oggi);
    connect(m_dal, &QDateEdit::dateChanged, this, &VistaReport::aggiorna);
    connect(m_al, &QDateEdit::dateChanged, this, &VistaReport::aggiorna);
}

void VistaReport::linguettaCambiata()
{
    auto* scheda = m_schede->currentWidget();
    m_sopra->setVisible(scheda != m_confronto && scheda != m_ferma);
    m_guadagno->impostaPeriodo(m_dal->date(), m_al->date());
    if (auto* v = qobject_cast<VistaServer*>(scheda))
        v->aggiorna();
    else
        aggiornaScontrini();
}

void VistaReport::mostraScontrini(const QDate& giorno)
{
    m_schede->setCurrentWidget(m_scontrini);
    impostaPeriodo(giorno, giorno);
}

void VistaReport::mostraGrafico(const QJsonArray& incassi)
{
    // Un giorno solo non ha niente da confrontare; oltre due mesi si va per mese
    const QDate dal = m_dal->date(), al = m_al->date();
    const bool mesi = dal.daysTo(al) > 61;
    QMap<QDate, qint64> somme;
    for (QDate g = mesi ? QDate(dal.year(), dal.month(), 1) : dal; g <= al; g = mesi ? g.addMonths(1) : g.addDays(1))
        somme[g] = 0;
    for (const auto& v : incassi) {
        const auto o = v.toObject();
        const QDate g = QDate::fromString(o.value("giorno").toString(), Qt::ISODate);
        somme[mesi ? QDate(g.year(), g.month(), 1) : g] += o.value("importo").toInteger();
    }
    m_grafico->setVisible(somme.size() > 1);
    QStringList etichette;
    for (auto it = somme.cbegin(); it != somme.cend(); ++it)
        etichette << (mesi ? QLocale(QLocale::Italian).standaloneMonthName(it.key().month(), QLocale::ShortFormat)
                      : somme.size() > 31 && it.key().day() % 5 != 1 ? QString() : QString::number(it.key().day()));
    m_grafico->imposta(etichette, incassi.isEmpty() ? QList<qint64>() : somme.values());
}

void VistaReport::impostaPeriodo(const QDate& dal, const QDate& al)
{
    const QSignalBlocker b1(m_dal), b2(m_al);
    m_dal->setDate(dal);
    m_al->setDate(al);
    aggiorna();
}

void VistaReport::impostaAnno(int anno)
{
    m_anno = anno;
    for (auto* b : std::as_const(m_scorciatoie))
        b->setVisible(anno == 0);
    m_mesi->setVisible(anno > 0);
    m_mesi->setCurrentIndex(0);
    m_confronto->impostaAnno(anno);
    m_schede->setTabVisible(m_schede->indexOf(m_ferma), anno == 0);   // è la merce di adesso
    const QDate oggi = QDate::currentDate();
    const QSignalBlocker b1(m_dal), b2(m_al);
    for (auto* d : {m_dal, m_al}) {
        d->clearMinimumDate();
        d->clearMaximumDate();
    }
    m_dal->setDate(anno ? QDate(anno, 1, 1) : QDate(oggi.year(), oggi.month(), 1));
    m_al->setDate(anno ? QDate(anno, 12, 31) : oggi);
    if (anno) {
        for (auto* d : {m_dal, m_al})
            d->setDateRange(QDate(anno, 1, 1), QDate(anno, 12, 31));
    }
}

void VistaReport::giornoNuovo(const QDate& prima, const QDate& oggi)
{
    if (m_anno != 0 || m_al->date() != prima)
        return;   // un periodo scelto a mano resta
    const QSignalBlocker b1(m_dal), b2(m_al);
    m_dal->setDate(QDate(oggi.year(), oggi.month(), 1));
    m_al->setDate(oggi);
}

void VistaReport::aggiornaScontrini()
{
    const QString periodo = filtroGiorni(QStringLiteral("data_ora"), m_dal->date(), m_al->date());
    if (m_schede->currentWidget() != m_scontrini || m_periodoScontrini == periodo)
        return;
    m_periodoScontrini = periodo;
    m_scontrini->carica(m_client, QStringLiteral("vendite?select=id,data_ora,tipo,stato,terminale_id,rt_azzeramento,rt_numero,totale&%1"
                                                 "&order=data_ora.desc&limit=3000").arg(periodo));
}

void VistaReport::mostraScontrino(const QJsonObject& scontrino)
{
    QDialog d(this);
    d.setObjectName("dialogo_scontrino");
    const auto quando = QDateTime::fromString(scontrino.value("data_ora").toString(), Qt::ISODate).toLocalTime();
    d.setWindowTitle(QStringLiteral("Scontrino del %1").arg(quando.toString(QStringLiteral("dd/MM/yyyy HH:mm"))));
    d.resize(720, 420);
    auto* l = new QVBoxLayout(&d);
    auto* totale = new QLabel(QStringLiteral("Totale %1").arg(euro(Money::fromCents(scontrino.value("totale").toInteger()))), &d);
    totale->setFont(fontGrande(font(), 13, true));
    l->addWidget(totale);
    auto* righe = new TabellaServer({
        {"descrizione", QStringLiteral("Articolo")},
        {"quantita", QStringLiteral("Quantità"), ColonnaServer::Quantita},
        {"prezzo_unitario", QStringLiteral("Prezzo €"), ColonnaServer::Euro},
        {"sconto", QStringLiteral("Sconto €"), ColonnaServer::Euro},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
        {"aliquota_bp", QStringLiteral("IVA"), ColonnaServer::Aliquota},
    }, &d);
    righe->setObjectName("righe_scontrino");
    l->addWidget(righe, 1);
    righe->carica(m_client, QStringLiteral("vendite_righe?select=descrizione,quantita,prezzo_unitario,sconto,totale,aliquota_bp"
                                           "&vendita_id=eq.%1&order=riga").arg(scontrino.value("id").toString()));
    auto* chiudi = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    connect(chiudi, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    l->addWidget(chiudi);
    d.exec();
}

QString VistaReport::filtroPeriodo() const
{
    return QStringLiteral("giorno=gte.%1&giorno=lte.%2")
        .arg(m_dal->date().toString(Qt::ISODate), m_al->date().toString(Qt::ISODate));
}

void VistaReport::mostraRiepilogo()
{
    qint64 totale = 0;
    int vendite = 0, resi = 0;
    QMap<QString, qint64> perTipo;
    for (const auto& v : m_incassi->righe()) {
        const auto o = v.toObject();
        totale += o.value("importo").toInteger();
        vendite += o.value("numero_vendite").toInt();
        resi += o.value("numero_resi").toInt();
        perTipo[nomeTipoPagamento(o.value("tipo_pagamento").toString())] += o.value("importo").toInteger();
    }
    QStringList dettaglio;
    for (auto it = perTipo.cbegin(); it != perTipo.cend(); ++it)
        dettaglio << QStringLiteral("%1 %2").arg(it.key(), euro(Money::fromCents(it.value())));
    // Uno scontrino pagato in due modi sta in due righe degli incassi: il numero giusto lo dà il server
    if (m_vendite >= 0 && m_resi >= 0) {
        vendite = m_vendite;
        resi = m_resi;
    }
    m_riepilogo->setText(QStringLiteral("Incassato %1 — %2 vendite, %3 resi   (%4)")
                             .arg(euro(Money::fromCents(totale))).arg(vendite).arg(resi)
                             .arg(dettaglio.join(QStringLiteral(" · "))));
}

void VistaReport::aggiorna()
{
    m_guadagno->impostaPeriodo(m_dal->date(), m_al->date());
    if (auto* v = qobject_cast<VistaServer*>(m_schede->currentWidget()))
        v->aggiorna();
    const QString periodo = filtroPeriodo();
    m_riepilogo->setText(QStringLiteral("Caricamento…"));
    m_periodoScontrini.clear();
    aggiornaScontrini();
    const int richiesta = ++m_richiesta;
    m_vendite = m_resi = -1;
    for (const bool reso : {false, true})
        m_client.conta(QStringLiteral("vendite?stato=eq.completata&tipo=eq.%1&%2")
                           .arg(reso ? QStringLiteral("reso") : QStringLiteral("vendita"),
                                filtroGiorni(QStringLiteral("data_ora"), m_dal->date(), m_al->date())),
                       [this, richiesta, reso](const RispostaServer& r) {
            if (richiesta != m_richiesta || !r.ok())
                return;
            (reso ? m_resi : m_vendite) = r.conteggio;
            if (m_riepilogo->text().startsWith(QStringLiteral("Incassato")))
                mostraRiepilogo();
        });

    m_client.leggi(QStringLiteral("v_incassi?%1&order=tipo_pagamento,terminale_id").arg(periodo),
                   [this, richiesta](const RispostaServer& r) {
        if (richiesta != m_richiesta)
            return;
        if (!r.ok()) {
            m_incassi->mostraErrore(r.errore);
            m_riepilogo->setText(QString());
            return;
        }
        mostraGrafico(r.json().array());
        const auto righe = somma(r.json().array(), {"tipo_pagamento", "terminale_id"},
                                 {"importo", "numero_vendite", "numero_resi"});
        m_incassi->mostra(righe);
        mostraRiepilogo();
    });

    m_client.leggi(QStringLiteral("v_venduto_reparto_iva?%1&order=numero_reparto,aliquota_bp").arg(periodo),
                   [this, richiesta](const RispostaServer& r) {
        if (richiesta != m_richiesta)
            return;
        if (!r.ok()) {
            m_reparti->mostraErrore(r.errore);
            return;
        }
        m_reparti->mostra(somma(r.json().array(), {"numero_reparto", "aliquota_bp", "natura"},
                                {"quantita", "totale", "imponibile", "imposta"}));
    });

    m_client.leggi(QStringLiteral("v_venduto_articoli?%1").arg(periodo), [this, richiesta](const RispostaServer& r) {
        if (richiesta != m_richiesta)
            return;
        if (!r.ok()) {
            m_articoli->mostraErrore(r.errore);
            return;
        }
        auto righe = somma(r.json().array(), {"articolo_id"}, {"quantita", "totale"});
        // Dal più venduto (in euro).
        QList<QJsonObject> lista;
        for (const auto& v : righe)
            lista << v.toObject();
        std::sort(lista.begin(), lista.end(), [](const QJsonObject& a, const QJsonObject& b) {
            return a.value("totale").toInteger() > b.value("totale").toInteger();
        });
        QJsonArray ordinate;
        for (const auto& o : lista)
            ordinate.append(o);
        m_articoli->mostra(ordinate);
    });
}

} // namespace mdr
