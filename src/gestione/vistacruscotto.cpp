#include "vistacruscotto.h"

#include "comune.h"
#include "core/quantita.h"
#include "stile.h"

#include <QSignalBlocker>
#include <QRegularExpression>
#include <QMessageBox>
#include <QDateEdit>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace mdr {

namespace {

QString nomePagamentoServer(const QString& tipo)
{
    if (tipo == QLatin1String("buono_pasto"))
        return QStringLiteral("Buoni pasto");
    if (tipo == QLatin1String("non_riscosso"))
        return QStringLiteral("Non riscosso");
    QString t = tipo;
    t.replace(QLatin1Char('_'), QLatin1Char(' '));
    return t.isEmpty() ? t : t.left(1).toUpper() + t.mid(1);
}

// Euro senza centesimi per i numeri grandi dei riquadri ("€ 1.234")
QString euroTondi(qint64 centesimi)
{
    return QStringLiteral("€ %1").arg(QLocale(QLocale::Italian).toString((centesimi + (centesimi >= 0 ? 50 : -50)) / 100));
}

QTableWidget* tabellina(const QStringList& titoli, QWidget* parent, const QString& nome)
{
    auto* t = new QTableWidget(0, int(titoli.size()), parent);
    t->setObjectName(nome);
    t->setProperty("compatta", true);   // piccole e solo da leggere
    QFont f = parent->font();
    f.setPointSizeF(f.pointSizeF());   // detto esplicito, se no vale quello grande delle tabelle
    t->setFont(f);
    t->setMinimumHeight(84);
    t->setHorizontalHeaderLabels(titoli);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionMode(QAbstractItemView::NoSelection);
    t->setFocusPolicy(Qt::NoFocus);
    t->setShowGrid(false);
    t->setAlternatingRowColors(true);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    return t;
}

QGroupBox* gruppo(const QString& titolo, QWidget* contenuto, QWidget* parent)
{
    auto* g = new QGroupBox(titolo, parent);
    auto* l = new QVBoxLayout(g);
    l->setContentsMargins(6, 6, 6, 6);
    l->addWidget(contenuto);
    return g;
}

} // namespace

GraficoBarre::GraficoBarre(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void GraficoBarre::imposta(const QStringList& etichette, const QList<qint64>& valori, int evidenziata)
{
    m_etichette = etichette;
    m_valori = valori;
    m_evidenziata = evidenziata;
    update();
}

void GraficoBarre::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const QRect area = rect().adjusted(4, 4, -4, -4);
    if (m_valori.isEmpty()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(area, Qt::AlignCenter, QStringLiteral("Nessuna vendita"));
        return;
    }
    const qint64 massimo = std::max<qint64>(1, *std::max_element(m_valori.cbegin(), m_valori.cend()));
    const QFontMetrics fm(font());
    const int altezzaTesto = fm.height();
    const int base = area.bottom() - altezzaTesto - 2;
    const int alto = area.top() + altezzaTesto + 2;
    const double passo = double(area.width()) / m_valori.size();
    const QColor colore = palette().color(QPalette::Highlight);
    for (int i = 0; i < m_valori.size(); ++i) {
        const int x = area.left() + int(i * passo);
        const int larghezza = std::max(2, int(passo * 0.7));
        const int sx = x + int((passo - larghezza) / 2);
        const qint64 v = std::max<qint64>(0, m_valori[i]);
        const int h = int(double(base - alto) * v / massimo);
        // Il giorno scelto pieno, gli altri tenui: si vede subito dove si è
        QColor c = colore;
        if (m_evidenziata >= 0 && i != m_evidenziata)
            c.setAlpha(90);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(sx, base - h, larghezza, h), 2, 2);
        p.setPen(palette().color(i == m_evidenziata || m_evidenziata < 0 ? QPalette::WindowText : QPalette::PlaceholderText));
        if (v > 0 && passo > fm.horizontalAdvance(QStringLiteral("9999")))
            p.drawText(QRect(x, base - h - altezzaTesto - 1, int(passo), altezzaTesto), Qt::AlignCenter,
                       QLocale(QLocale::Italian).toString((v + 50) / 100));
        if (i < m_etichette.size())
            p.drawText(QRect(x, base + 2, int(passo), altezzaTesto), Qt::AlignCenter, m_etichette[i]);
    }
    p.setPen(palette().color(QPalette::Mid));
    p.drawLine(area.left(), base, area.right(), base);
}

QLabel* VistaCruscotto::riquadro(QGridLayout* griglia, int colonna, const QString& titolo, const QString& nome)
{
    auto* cornice = new QFrame(this);
    cornice->setObjectName("riquadro");
    cornice->setStyleSheet(QStringLiteral("#riquadro { background: palette(base); border: 1px solid palette(mid); border-radius: 8px; }"));
    auto* l = new QVBoxLayout(cornice);
    l->setContentsMargins(14, 6, 14, 7);
    l->setSpacing(2);
    auto* t = nota(titolo, cornice);
    auto* valore = new QLabel(QStringLiteral("—"), cornice);
    valore->setObjectName(nome);
    valore->setFont(fontGrande(font(), 20, true));
    l->addWidget(t);
    l->addWidget(valore);
    l->addStretch();
    griglia->addWidget(cornice, 0, colonna);
    return valore;
}

VistaCruscotto::VistaCruscotto(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);

    auto* barra = new QHBoxLayout;
    auto* titolo = new QLabel(QStringLiteral("Giornata del"), this);
    titolo->setFont(fontGrande(font(), 12, true));
    m_giorno = new QDateEdit(QDate::currentDate(), this);
    m_giorno->setObjectName("cruscotto_giorno");
    m_giorno->setCalendarPopup(true);
    m_giorno->setDisplayFormat(QStringLiteral("dddd dd/MM/yyyy"));
    m_giorno->setMaximumDate(QDate::currentDate());
    auto* oggi = new QPushButton(QStringLiteral("Oggi"), this);
    auto* aggiorna = pulsanteAggiorna(this);
    m_stato = nota(QString(), this);
    m_stato->setWordWrap(false);
    m_stato->setObjectName("cruscotto_stato");
    barra->addWidget(titolo);
    barra->addWidget(m_giorno);
    barra->addWidget(oggi);
    barra->addWidget(aggiorna);
    barra->addStretch();
    barra->addWidget(m_stato);
    layout->addLayout(barra);
    m_server = new QLabel(this);
    m_server->setObjectName("cruscotto_server");
    m_server->setWordWrap(true);
    m_server->setTextFormat(Qt::RichText);
    layout->addWidget(m_server);
    m_avvisi = new QWidget(this);
    m_avvisi->setObjectName("cruscotto_avvisi");
    auto* la = new QVBoxLayout(m_avvisi);
    la->setContentsMargins(0, 0, 0, 0);
    la->setSpacing(6);
    m_avvisi->hide();
    layout->addWidget(m_avvisi);

    auto* riquadri = new QGridLayout;
    m_incasso = riquadro(riquadri, 0, QStringLiteral("Incasso"), "cruscotto_incasso");
    m_confronto = nota(QString(), m_incasso->parentWidget());
    m_confronto->setObjectName("cruscotto_confronto");
    m_confronto->setWordWrap(false);
    static_cast<QVBoxLayout*>(m_incasso->parentWidget()->layout())->insertWidget(2, m_confronto);
    m_scontrini = riquadro(riquadri, 1, QStringLiteral("Scontrini"), "cruscotto_scontrini");
    m_medio = riquadro(riquadri, 2, QStringLiteral("Scontrino medio"), "cruscotto_medio");
    m_mese = riquadro(riquadri, 3, QStringLiteral("Incasso del mese"), "cruscotto_mese");
    layout->addLayout(riquadri);

    auto* centro = new QHBoxLayout;
    m_giorni = new GraficoBarre(this);
    m_giorni->setObjectName("cruscotto_giorni");
    centro->addWidget(gruppo(QStringLiteral("Ultimi 14 giorni (€)"), m_giorni, this), 3);
    m_daFare = new QWidget(this);
    m_daFare->setObjectName("cruscotto_da_fare");
    new QVBoxLayout(m_daFare);
    // Con tante voci scorre: se no allungherebbe la finestra oltre lo schermo
    m_daFare->layout()->setContentsMargins(4, 0, 4, 0);
    m_daFare->layout()->setSpacing(0);
    auto* scorri = new QScrollArea(this);
    scorri->setWidgetResizable(true);
    scorri->setFrameShape(QFrame::NoFrame);
    scorri->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scorri->setMinimumHeight(78);
    scorri->setStyleSheet(QStringLiteral("QScrollArea, #cruscotto_da_fare { background: transparent; }"));
    scorri->setWidget(m_daFare);
    centro->addWidget(gruppo(QStringLiteral("Da fare"), scorri, this), 2);
    layout->addLayout(centro, 3);

    auto* sotto = new QHBoxLayout;
    m_ore = new GraficoBarre(this);
    m_ore->setObjectName("cruscotto_ore");
    sotto->addWidget(gruppo(QStringLiteral("Per ora (€)"), m_ore, this), 3);
    m_pagamenti = tabellina({QStringLiteral("Pagamento"), QStringLiteral("€")}, this, "cruscotto_pagamenti");
    sotto->addWidget(gruppo(QStringLiteral("Pagamenti"), m_pagamenti, this), 2);
    m_articoli = tabellina({QStringLiteral("Articolo"), QStringLiteral("Q.tà"), QStringLiteral("€")}, this, "cruscotto_articoli");
    sotto->addWidget(gruppo(QStringLiteral("Più venduti"), m_articoli, this), 3);
    m_casse = tabellina({QStringLiteral("Cassa"), QStringLiteral("€"), QStringLiteral("Collegata")}, this, "cruscotto_casse");
    sotto->addWidget(gruppo(QStringLiteral("Casse"), m_casse, this), 2);
    layout->addLayout(sotto, 2);

    connect(aggiorna, &QPushButton::clicked, this, &VistaCruscotto::aggiorna);
    connect(oggi, &QPushButton::clicked, this, [this] {
        m_giorno->setMaximumDate(QDate::currentDate());
        m_giorno->setDate(QDate::currentDate());
        this->aggiorna();
    });
    connect(m_giorno, &QDateEdit::dateChanged, this, &VistaCruscotto::aggiorna);
}

void VistaCruscotto::aggiorna()
{
    m_stato->setText(QStringLiteral("Aggiornamento…"));
    QPointer<VistaCruscotto> io(this);
    m_client.rpc(QStringLiteral("cruscotto"), {{"p_giorno", m_giorno->date().toString(Qt::ISODate)}},
                 [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->m_stato->setText(QStringLiteral("Errore: %1").arg(r.errore));
            return;
        }
        io->mostra(r.json().object());
    });
    m_client.rpc(QStringLiteral("salute_server"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (r.ok())
            io->mostraServer(r.json().object());
        else
            io->m_server->setText(QStringLiteral("Stato del server non disponibile: %1").arg(r.errore.toHtmlEscaped()));
    });
    // Fatture elettroniche: solo gli avvisi (il dettaglio è nella scheda Fatture). Server non
    // aggiornato o operatore senza permesso: niente.
    m_client.rpc(QStringLiteral("stato_sdi"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        io->mostraSdi(r.ok() ? r.json().object() : QJsonObject());
    });
}

void VistaCruscotto::giornoNuovo(const QDate& prima, const QDate& oggi)
{
    const QSignalBlocker blocco(m_giorno);
    m_giorno->setMaximumDate(oggi);
    if (m_giorno->date() == prima)
        m_giorno->setDate(oggi);   // chi guarda un giorno passato ci resta
}

VistaCruscotto::Avviso VistaCruscotto::avvisoServer(const QString& testo)
{
    const QString copie = QStringLiteral(
        "Il server fa una copia di sicurezza da solo, pochi minuti dopo l'accensione e poi ogni 4 ore.\n\n"
        "1. Controllare che il PC del server sia acceso e che il disco non sia pieno.\n"
        "2. Riavviare il PC del server e aspettare un quarto d'ora.\n"
        "3. Tornare qui e premere Aggiorna.\n\n"
        "Se l'avviso resta, segnalarlo a chi segue il programma. Intanto si può vendere normalmente.");
    if (testo.startsWith(QStringLiteral("Nessun backup")))
        return {QStringLiteral("Manca la copia di sicurezza dei dati"), QStringLiteral("Il server non ne ha ancora fatta nessuna"), {}, copie};
    static const QRegularExpression scoperte(QStringLiteral("^(\\d+) vendite non ancora in un backup \\(ultimo riuscito: (.*)\\)$"));
    if (const auto m = scoperte.match(testo); m.hasMatch())
        return {QStringLiteral("La copia di sicurezza dei dati è in ritardo"),
                QStringLiteral("%1 vendite non ci sono ancora; l'ultima copia è del %2").arg(m.captured(1), m.captured(2)), {}, copie};
    if (testo.startsWith(QStringLiteral("L'ultimo backup")))
        return {QStringLiteral("L'ultima copia di sicurezza dei dati non è riuscita"), testo.section(QStringLiteral(": "), 1), {}, copie};
    if (testo.contains(QStringLiteral("rova di ripristino"))) {
        const bool fallita = !testo.startsWith(QStringLiteral("Prova"));
        return {fallita ? QStringLiteral("La copia di sicurezza non ha passato il controllo")
                        : QStringLiteral("Copia di sicurezza da controllare"),
                fallita ? QStringLiteral("Il server ha provato a rileggerla e non ci è riuscito")
                        : QStringLiteral("Il server la rilegge da solo una volta al mese"), {},
                QStringLiteral("Una volta al mese, quando si accende, il server prova a rileggere la copia di sicurezza "
                               "per essere sicuro che funzioni.\n\nRiavviare il PC del server a negozio chiuso, aspettare "
                               "una mezz'ora e premere Aggiorna.\n\nSe l'avviso resta, segnalarlo a chi segue il programma."), fallita};
    }
    return {testo, {}, {}, testo + QStringLiteral("\n\nSegnalarlo a chi segue il programma.")};
}

VistaCruscotto::Avviso VistaCruscotto::avvisoSdi(const QString& testo)
{
    const QString fatture = QStringLiteral("fatture");
    if (testo.startsWith(QStringLiteral("Fatture elettroniche non collegate")))
        return {QStringLiteral("Fatture elettroniche non collegate"), QStringLiteral("Finché non si collega Aruba o Openapi le fatture non partono"), fatture, {}};
    if (testo.contains(QStringLiteral("da caricare sul sito di Aruba")))
        return {testo, QStringLiteral("Scheda Fatture, tasto «Aruba»"), fatture, {}, false};
    if (testo.startsWith(QStringLiteral("Collegamento salvato")))
        return {testo, {}, fatture, {}, false};
    if (testo.startsWith(QStringLiteral("Modalità PROVA")))
        return {QStringLiteral("Fatture in modalità prova"), QStringLiteral("Non arrivano all'Agenzia delle Entrate"), fatture, {}, false};
    if (testo.contains(QStringLiteral("SCADUTO")))
        return {QStringLiteral("Il collegamento per le fatture è scaduto"), QStringLiteral("Va ricollegato l'account Openapi"), fatture, {}};
    static const QRegularExpression scade(QStringLiteral("scade il ([\\d/]+)"));
    if (const auto m = scade.match(testo); m.hasMatch())
        return {QStringLiteral("Il collegamento per le fatture scade il %1").arg(m.captured(1)),
                QStringLiteral("Va ricollegato l'account Openapi prima di allora"), fatture, {}, false};
    if (testo.contains(QStringLiteral("connettore SDI non")))
        return {QStringLiteral("Le fatture non stanno partendo"), QStringLiteral("La parte del server che le invia non risponde"), {},
                QStringLiteral("Le fatture restano in attesa e non si perdono.\n\n"
                               "Riavviare il PC del server, aspettare qualche minuto e premere Aggiorna.\n\n"
                               "Se l'avviso resta, segnalarlo a chi segue il programma.\n\nMessaggio del server: ") + testo};
    if (testo.contains(QStringLiteral("in attesa di invio")))
        return {QStringLiteral("Ci sono fatture che aspettano di partire"), testo, fatture, {}};
    if (testo.startsWith(QStringLiteral("Connettore SDI: ")))
        return {QStringLiteral("Problema con l'invio delle fatture"), testo.section(QStringLiteral(": "), 1), fatture, {}};
    return {testo, {}, fatture, {}};
}

void VistaCruscotto::mostraSdi(const QJsonObject& stato)
{
    m_avvisiSdi.clear();
    for (const auto& a : stato.value("avvisi").toArray())
        m_avvisiSdi << avvisoSdi(a.toString());
    mostraAvvisi();
}

void VistaCruscotto::mostraAvvisi()
{
    auto* l = m_avvisi->layout();
    while (auto* voce = l->takeAt(0)) {
        delete voce->widget();
        delete voce;
    }
    auto tutti = m_avvisiServer + m_avvisiSdi;
    std::stable_sort(tutti.begin(), tutti.end(), [](const Avviso& a, const Avviso& b) { return a.grave && !b.grave; });
    const auto& c = coloriAttuali();
    for (const auto& a : std::as_const(tutti)) {
        const QColor colore = a.grave ? c.pericolo : c.avviso;
        auto* riga = new QFrame(m_avvisi);
        riga->setObjectName("avviso");
        riga->setStyleSheet(QStringLiteral("#avviso { background: %1; border: 1px solid %2; border-left: 5px solid %3; border-radius: 6px; }")
                                .arg(c.superficie.name(), c.bordo.name(), colore.name()));
        auto* lr = new QHBoxLayout(riga);
        lr->setContentsMargins(12, 5, 6, 5);
        lr->setSpacing(10);
        auto* segno = new QLabel(riga);
        segno->setPixmap(iconaMenu(QStringLiteral("attenzione"), colore, 48).pixmap(24, 24));
        lr->addWidget(segno);
        auto* testo = new QLabel(QStringLiteral("<b>%1</b>%2").arg(a.titolo.toHtmlEscaped(),
                                     a.dettaglio.isEmpty() ? QString()
                                                           : QStringLiteral("<br><span style='color:%1'>%2</span>")
                                                                 .arg(c.testoSecondario.name(), a.dettaglio.toHtmlEscaped())), riga);
        testo->setObjectName("avviso_testo");
        testo->setTextFormat(Qt::RichText);
        testo->setWordWrap(true);
        lr->addWidget(testo, 1);
        auto* tasto = new QPushButton(a.dove.isEmpty() ? QStringLiteral("Cosa fare") : QStringLiteral("Vai alle fatture"), riga);
        tasto->setObjectName("avviso_tasto");
        tasto->setMinimumHeight(36);
        connect(tasto, &QPushButton::clicked, this, [this, a] {
            if (!a.dove.isEmpty()) {
                emit apri(a.dove);
                return;
            }
            auto* m = new QMessageBox(QMessageBox::Information, a.titolo, a.cosaFare, QMessageBox::Ok, this);
            m->setObjectName("cosa_fare");
            m->setAttribute(Qt::WA_DeleteOnClose);
            m->open();
        });
        lr->addWidget(tasto);
        l->addWidget(riga);
    }
    m_avvisi->setVisible(!tutti.isEmpty());
    m_server->setVisible(tutti.size() < 2);   // con più avvisi serve spazio, e le copie sono già lì
}

void VistaCruscotto::mostraServer(const QJsonObject& s)
{
    auto quando = [](const QJsonValue& v) {
        const auto t = QDateTime::fromString(v.toString(), Qt::ISODateWithMs).toLocalTime();
        if (!t.isValid())
            return QStringLiteral("mai");
        const QDate oggi = QDate::currentDate();
        return t.date() == oggi              ? QStringLiteral("oggi alle %1").arg(t.toString("HH:mm"))
               : t.date() == oggi.addDays(-1) ? QStringLiteral("ieri alle %1").arg(t.toString("HH:mm"))
                                              : t.toString("dd/MM/yyyy HH:mm");
    };
    auto mega = [](qint64 byte) { return QLocale().toString(double(byte) / (1024 * 1024), 'f', 0) + QStringLiteral(" MB"); };
    const auto backup = s.value("backup").toObject();
    const auto ripristino = s.value("ripristino").toObject();
    QStringList parti;
    parti << QStringLiteral("copia di sicurezza %1%2").arg(quando(backup.value("at")),
                                              backup.isEmpty() ? QString()
                                              : backup.value("esito").toBool() ? QStringLiteral(" (%1)").arg(mega(backup.value("dimensione").toInteger()))
                                                                               : QStringLiteral(" (non riuscito)"));
    parti << QStringLiteral("controllo della copia %1%2").arg(quando(ripristino.value("at")),
                                                            ripristino.isEmpty() || ripristino.value("esito").toBool()
                                                                ? QString() : QStringLiteral(" (non riuscita)"));
    parti << QStringLiteral("dati %1").arg(mega(s.value("dimensione_database").toInteger()));
    if (const int ritardo = s.value("vendite_in_ritardo").toInt())
        parti << QStringLiteral("%1 vendite di oggi arrivate in ritardo").arg(ritardo);
    const QString testo = QStringLiteral("<span style='color:palette(placeholder-text)'>Server: %1</span>")
                        .arg(parti.join(QStringLiteral(" · ")).toHtmlEscaped());
    m_server->setText(testo);
    m_server->setToolTip(QStringLiteral("Il server copia i dati da solo e una volta al mese controlla che la copia si rilegga"));
    m_avvisiServer.clear();
    for (const auto& a : s.value("avvisi").toArray())
        m_avvisiServer << avvisoServer(a.toString());
    mostraAvvisi();
}

void VistaCruscotto::mostra(const QJsonObject& d)
{
    const QLocale it(QLocale::Italian);
    const auto oggi = d.value("oggi").toObject();
    const qint64 incasso = oggi.value("incasso").toInteger();
    const qint64 prima = d.value("settimana_scorsa").toInteger();
    m_incasso->setText(euro(Money::fromCents(incasso)));
    if (prima > 0) {
        const double variazione = (incasso - prima) * 100.0 / prima;
        m_confronto->setText(QStringLiteral("%1%2% su %3 scorso")
                                 .arg(variazione >= 0 ? QStringLiteral("+") : QString())
                                 .arg(it.toString(variazione, 'f', 0))
                                 .arg(it.dayName(QDate::fromString(d.value("giorno").toString(), Qt::ISODate).dayOfWeek())));
        m_confronto->setToolTip(QStringLiteral("Stesso giorno della settimana scorsa: %1").arg(euroTondi(prima)));
        m_confronto->setStyleSheet(variazione >= 0 ? QStringLiteral("color: %1;").arg(coloriAttuali().successo.name()) : QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));
    } else {
        m_confronto->setText(QStringLiteral("nessun confronto"));
        m_confronto->setToolTip(QString());
        m_confronto->setStyleSheet(QString());
    }
    const int resi = oggi.value("resi").toInt();
    m_scontrini->setText(resi ? QStringLiteral("%1  (%2 resi)").arg(oggi.value("scontrini").toInt()).arg(resi)
                              : QString::number(oggi.value("scontrini").toInt()));
    m_medio->setText(euro(Money::fromCents(oggi.value("medio").toInteger())));
    m_mese->setText(euroTondi(d.value("mese").toInteger()));
    m_mese->setToolTip(QStringLiteral("%1 scontrini nel mese").arg(d.value("mese_scontrini").toInteger()));

    QStringList etichette;
    QList<qint64> valori;
    for (const auto& v : d.value("giorni").toArray()) {
        const auto g = v.toObject();
        const QDate data = QDate::fromString(g.value("giorno").toString(), Qt::ISODate);
        etichette << it.dayName(data.dayOfWeek(), QLocale::NarrowFormat) + QString::number(data.day());
        valori << g.value("incasso").toInteger();
    }
    m_giorni->imposta(etichette, valori, int(valori.size()) - 1);

    // Ore dalle 7 alle 21 (e quelle fuori, se ci sono vendite)
    QMap<int, qint64> perOra;
    for (const auto& v : d.value("ore").toArray())
        perOra[v.toObject().value("ora").toInt()] = v.toObject().value("incasso").toInteger();
    const int dalle = std::min(7, perOra.isEmpty() ? 7 : perOra.firstKey());
    const int alle = std::max(21, perOra.isEmpty() ? 21 : perOra.lastKey());
    QStringList ore;
    QList<qint64> incassi;
    for (int h = dalle; h <= alle; ++h) {
        ore << QString::number(h);
        incassi << perOra.value(h);
    }
    m_ore->imposta(ore, perOra.isEmpty() ? QList<qint64>{} : incassi);

    const auto pagamenti = d.value("pagamenti").toArray();
    m_pagamenti->setRowCount(int(pagamenti.size()));
    for (int i = 0; i < pagamenti.size(); ++i) {
        const auto p = pagamenti[i].toObject();
        m_pagamenti->setItem(i, 0, cella(nomePagamentoServer(p.value("tipo").toString())));
        m_pagamenti->setItem(i, 1, cella(Money::fromCents(p.value("importo").toInteger()).toString(), true));
    }
    const auto articoli = d.value("articoli").toArray();
    m_articoli->setRowCount(int(articoli.size()));
    for (int i = 0; i < articoli.size(); ++i) {
        const auto a = articoli[i].toObject();
        m_articoli->setItem(i, 0, cella(a.value("descrizione").toString()));
        m_articoli->setItem(i, 1, cella(Quantita::fromMillesimi(a.value("quantita").toInteger()).toString(), true));
        m_articoli->setItem(i, 2, cella(Money::fromCents(a.value("totale").toInteger()).toString(), true));
    }
    const auto casse = d.value("casse").toArray();
    m_casse->setRowCount(int(casse.size()));
    const auto adesso = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < casse.size(); ++i) {
        const auto c = casse[i].toObject();
        m_casse->setItem(i, 0, cella(c.value("descrizione").toString().isEmpty() ? c.value("id").toString()
                                                                                 : c.value("descrizione").toString()));
        m_casse->setItem(i, 1, cella(Money::fromCents(c.value("incasso").toInteger()).toString(), true));
        const auto contatto = QDateTime::fromString(c.value("ultimo_contatto").toString(), Qt::ISODateWithMs);
        auto* stato = cella(!contatto.isValid() ? QStringLiteral("mai")
                            : contatto.secsTo(adesso) < 15 * 60 ? QStringLiteral("sì, %1").arg(contatto.toLocalTime().toString("HH:mm"))
                                                                : contatto.toLocalTime().toString("dd/MM HH:mm"));
        // Una cassa che non si sente da più di un'ora in orario di negozio va guardata
        stato->setForeground(contatto.isValid() && contatto.secsTo(adesso) < 60 * 60 ? QBrush(coloriAttuali().successo)
                                                                                     : QBrush(coloriAttuali().pericolo));
        stato->setToolTip(QStringLiteral("Ultimo contatto col server della cassa %1").arg(c.value("id").toString()));
        m_casse->setItem(i, 2, stato);
    }

    // Da fare: solo le voci con qualcosa, ognuna porta alla scheda giusta
    auto* lf = m_daFare->layout();
    while (auto* item = lf->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const auto f = d.value("da_fare").toObject();
    struct Voce {
        const char* chiave;
        const char* uno;
        const char* tanti;
        const char* dove;
        const char* icona;
    };
    const Voce voci[] = {
        {"carichi_da_approvare", "carico da approvare", "carichi da approvare", "magazzino", "magazzino"},
        {"fatture_da_controllare", "fattura in entrata da controllare", "fatture in entrata da controllare", "magazzino", "fatture"},
        {"prezzi_da_rivedere", "prezzo da rivedere (costo salito)", "prezzi da rivedere (costo salito)", "prezzi", "articoli"},
        {"sottoscorta", "articolo sotto scorta", "articoli sotto scorta", "magazzino", "magazzino"},
        {"etichette_da_stampare", "etichetta da stampare", "etichette da stampare", "etichette", "etichette"},
        {"resi_da_verificare", "reso da verificare", "resi da verificare", "resi", "resi"},
        {"chiusure_da_controllare", "chiusura che non quadra", "chiusure che non quadrano", "chiusure", "chiusure"},
    };
    int quante = 0;
    for (const auto& v : voci) {
        const int n = f.value(QLatin1String(v.chiave)).toInt();
        if (n <= 0)
            continue;
        // Righe cliccabili: disegno della scheda, quante sono, e a destra "Apri"
        auto* b = new QPushButton(QStringLiteral("%1 %2").arg(n).arg(QString::fromUtf8(n == 1 ? v.uno : v.tanti)), m_daFare);
        b->setObjectName(QStringLiteral("da_fare_%1").arg(QLatin1String(v.chiave)));
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(QStringLiteral("QPushButton { text-align: left; padding: 9px 60px 9px 6px; border: none;"
                                        " border-bottom: 1px solid palette(mid); border-radius: 0; background: transparent; }"
                                        "QPushButton:hover { color: palette(highlight); }"));
        b->setProperty("icona_fissa", true);
        b->setIcon(iconaMenu(QString::fromLatin1(v.icona), coloriAttuali().primario, 40));
        b->setIconSize(QSize(20, 20));
        b->setMinimumHeight(42);
        auto* freccia = new QLabel(QStringLiteral("Apri ›"), b);
        freccia->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(coloriAttuali().primario.name()));
        freccia->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto* lb = new QHBoxLayout(b);
        lb->setContentsMargins(0, 0, 8, 0);
        lb->addWidget(freccia, 0, Qt::AlignRight | Qt::AlignVCenter);
        connect(b, &QPushButton::clicked, this, [this, dove = QString::fromLatin1(v.dove)] { emit apri(dove); });
        lf->addWidget(b);
        ++quante;
    }
    if (quante == 0) {
        lf->addWidget(nota(QStringLiteral("Tutto a posto: niente in sospeso."), m_daFare));
    }
    static_cast<QVBoxLayout*>(lf)->addStretch();
    m_stato->setText(QStringLiteral("Aggiornato alle %1").arg(QTime::currentTime().toString("HH:mm")));
}

} // namespace mdr
