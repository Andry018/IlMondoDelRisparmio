#include "confrontoanni.h"

#include "comune.h"
#include "stile.h"
#include "tabellaserver.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLocale>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

namespace mdr {

namespace {

const QColor kGrigioConfronto(0x9a, 0xa6, 0xb1);

QString nomeMese(int mese, QLocale::FormatType formato = QLocale::LongFormat)
{
    QString n = QLocale(QLocale::Italian).standaloneMonthName(mese, formato);
    if (!n.isEmpty())
        n[0] = n[0].toUpper();
    return n;
}

QString euroTondo(qint64 centesimi)
{
    return QStringLiteral("€ %1").arg(QLocale(QLocale::Italian).toString((centesimi + (centesimi >= 0 ? 50 : -50)) / 100));
}

QString variazione(qint64 ora, qint64 prima)
{
    if (prima <= 0)
        return QStringLiteral("—");
    const int p = qRound((ora - prima) * 100.0 / prima);
    return QStringLiteral("%1%2%").arg(p > 0 ? QStringLiteral("+") : p < 0 ? QStringLiteral("−") : QString()).arg(std::abs(p));
}

} // namespace

GraficoAnni::GraficoAnni(QWidget* parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void GraficoAnni::imposta(int anno, const QList<qint64>& valori, int confronto, const QList<qint64>& valoriConfronto)
{
    m_anno = anno;
    m_valori = valori;
    m_confronto = confronto;
    m_valoriConfronto = valoriConfronto;
    update();
}

QRect GraficoAnni::area() const
{
    const int testo = fontMetrics().height();
    return rect().adjusted(fontMetrics().horizontalAdvance(QStringLiteral("100.000")) + 14, testo + 14, -8, -testo - 8);
}

void GraficoAnni::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto& c = coloriAttuali();
    p.setPen(c.bordo);
    p.setBrush(c.superficie);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    if (m_valori.size() != 12)
        return;
    const QRect a = area();
    const int testo = fontMetrics().height();

    qint64 massimo = 1;
    for (const auto& serie : {m_valori, m_valoriConfronto})
        for (const qint64 v : serie)
            massimo = std::max(massimo, v);
    // Scala tonda: 1, 2 o 5 per una potenza di dieci, con non più di quattro righe
    qint64 passo = 100;
    for (qint64 base = 100;; base *= 10) {
        bool trovato = false;
        for (const int m : {1, 2, 5})
            if (base * m * 4 >= massimo) {
                passo = base * m;
                trovato = true;
                break;
            }
        if (trovato)
            break;
    }
    const qint64 cima = (massimo + passo - 1) / passo * passo;
    const auto y = [&](qint64 v) { return a.bottom() - double(a.height()) * std::max<qint64>(0, v) / cima; };
    for (qint64 v = 0; v <= cima; v += passo) {
        p.setPen(QPen(v == 0 ? c.testoSecondario : c.bordo, 1));
        p.drawLine(QPointF(a.left(), y(v)), QPointF(a.right(), y(v)));
        p.setPen(c.testoSecondario);
        p.drawText(QRectF(0, y(v) - testo / 2.0, a.left() - 6, testo), Qt::AlignRight | Qt::AlignVCenter,
                   QLocale(QLocale::Italian).toString(v / 100));
    }

    // Legenda: quadratino colorato e anno
    int x = a.left();
    const auto voce = [&](int anno, const QColor& colore) {
        p.setPen(Qt::NoPen);
        p.setBrush(colore);
        p.drawRoundedRect(QRectF(x, 8 + (testo - 10) / 2.0, 10, 10), 2, 2);
        p.setPen(c.testo);
        const QString t = QString::number(anno);
        p.drawText(QRectF(x + 15, 8, 60, testo), Qt::AlignVCenter | Qt::AlignLeft, t);
        x += 15 + fontMetrics().horizontalAdvance(t) + 18;
    };
    if (m_confronto)
        voce(m_confronto, kGrigioConfronto);
    voce(m_anno, c.primario);
    p.setPen(c.testoSecondario);
    p.drawText(QRectF(x, 8, a.right() - x, testo), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("incasso in euro"));

    const double largo = a.width() / 12.0;
    const double barra = std::min(26.0, (largo * 0.72 - 2) / 2);
    const auto colonna = [&](double sx, qint64 v, const QColor& colore) {
        if (v <= 0)
            return;
        const double alto = std::max(1.0, a.bottom() - y(v)), r = std::min(4.0, alto);
        QPainterPath forma;   // angoli tondi solo in cima
        forma.moveTo(sx, a.bottom());
        forma.lineTo(sx, a.bottom() - alto + r);
        forma.quadTo(sx, a.bottom() - alto, sx + r, a.bottom() - alto);
        forma.lineTo(sx + barra - r, a.bottom() - alto);
        forma.quadTo(sx + barra, a.bottom() - alto, sx + barra, a.bottom() - alto + r);
        forma.lineTo(sx + barra, a.bottom());
        forma.closeSubpath();
        p.fillPath(forma, colore);
    };
    for (int m = 0; m < 12; ++m) {
        const double sx = a.left() + m * largo, centro = sx + largo / 2;
        if (m == m_sopra)
            p.fillRect(QRectF(sx, a.top(), largo, a.height()), QColor(c.primario.red(), c.primario.green(), c.primario.blue(), 22));
        if (m_confronto) {
            colonna(centro - barra - 1, m_valoriConfronto.value(m), kGrigioConfronto);
            colonna(centro + 1, m_valori[m], c.primario);
        } else {
            colonna(centro - barra / 2, m_valori[m], c.primario);
        }
        p.setPen(m == m_sopra ? c.testo : c.testoSecondario);
        p.drawText(QRectF(sx, a.bottom() + 4, largo, testo), Qt::AlignCenter, nomeMese(m + 1, QLocale::ShortFormat));
    }
}

void GraficoAnni::mouseMoveEvent(QMouseEvent* e)
{
    const QRect a = area();
    const QPoint punto = e->position().toPoint();
    const int mese = m_valori.size() == 12 && punto.x() >= a.left() && punto.x() < a.right()
                         ? std::min(11, int((punto.x() - a.left()) * 12.0 / a.width())) : -1;
    if (mese != m_sopra) {
        m_sopra = mese;
        update();
    }
    if (mese < 0) {
        QToolTip::hideText();
        return;
    }
    QString t = QStringLiteral("%1\n%2: %3").arg(nomeMese(mese + 1)).arg(m_anno).arg(euroTondo(m_valori[mese]));
    if (m_confronto)
        t += QStringLiteral("\n%1: %2").arg(m_confronto).arg(euroTondo(m_valoriConfronto.value(mese)));
    QToolTip::showText(e->globalPosition().toPoint(), t, this);
}

void GraficoAnni::leaveEvent(QEvent* e)
{
    m_sopra = -1;
    update();
    QWidget::leaveEvent(e);
}

ConfrontoAnni::ConfrontoAnni(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    auto* barra = new QHBoxLayout;
    m_titolo = new QLabel(this);
    m_titolo->setObjectName("confronto_titolo");
    m_titolo->setFont(fontGrande(font(), 13, true));
    m_titolo->setWordWrap(true);
    barra->addWidget(m_titolo, 1);
    barra->addWidget(new QLabel(QStringLiteral("Confronta con"), this));
    m_con = new QComboBox(this);
    m_con->setObjectName("confronto_con");
    connect(m_con, &QComboBox::activated, this, &ConfrontoAnni::ridisegna);
    barra->addWidget(m_con);
    barra->addWidget(pulsanteEsporta(this, QStringLiteral("confronto-anni"), [this] {
        FoglioXlsx f{QStringLiteral("Confronto anni"), {}, {}};
        for (int c = 0; c < m_tabella->columnCount(); ++c)
            f.intestazioni << m_tabella->horizontalHeaderItem(c)->text();
        for (int r = 0; r < m_tabella->rowCount(); ++r) {
            QStringList celle;
            for (int c = 0; c < m_tabella->columnCount(); ++c)
                celle << m_tabella->item(r, c)->text();
            f.righe << celle;
        }
        return QList<FoglioXlsx>{f};
    }));
    layout->addLayout(barra);
    m_nota = nota(QString(), this);
    m_nota->setObjectName("confronto_nota");
    layout->addWidget(m_nota);
    m_grafico = new GraficoAnni(this);
    layout->addWidget(m_grafico, 2);
    m_tabella = new QTableWidget(this);
    m_tabella->setObjectName("confronto_tabella");
    m_tabella->setProperty("compatta", true);   // tredici righe da vedere insieme, solo da leggere
    m_tabella->verticalHeader()->hide();
    m_tabella->verticalHeader()->setDefaultSectionSize(28);
    m_tabella->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tabella->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tabella->setAlternatingRowColors(true);
    layout->addWidget(m_tabella, 3);
}

void ConfrontoAnni::aggiorna()
{
    if (m_dati.isEmpty())
        m_titolo->setText(QStringLiteral("Caricamento…"));
    QPointer<ConfrontoAnni> io(this);
    m_client.rpc(QStringLiteral("incassi_mensili"), {}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (r.ok())
            io->mostra(r.json().object());
        else
            io->m_titolo->setText(QStringLiteral("Confronto non disponibile: %1").arg(r.errore));
    });
}

void ConfrontoAnni::mostra(const QJsonObject& dati)
{
    m_dati = dati;
    const int anno = m_anno ? m_anno : QDate::fromString(dati.value("oggi").toString(), Qt::ISODate).year();
    QList<int> anni;
    for (const auto& v : dati.value("mesi").toArray())
        if (const int a = v.toObject().value("anno").toInt(); !anni.contains(a))
            anni << a;
    std::sort(anni.begin(), anni.end(), std::greater<>());
    // Resta l'anno scelto prima; se no il precedente a quello che si guarda
    const int scelto = m_con->currentData().toInt();
    const QSignalBlocker blocco(m_con);
    m_con->clear();
    for (const int a : std::as_const(anni))
        if (a != anno)
            m_con->addItem(QString::number(a), a);
    int i = m_con->findData(scelto);
    for (int k = 0; i < 0 && k < m_con->count(); ++k)
        if (m_con->itemData(k).toInt() < anno)
            i = k;
    m_con->setCurrentIndex(std::max(i, 0));
    m_con->setEnabled(m_con->count() > 0);
    ridisegna();
}

void ConfrontoAnni::ridisegna()
{
    const QDate oggi = QDate::fromString(m_dati.value("oggi").toString(), Qt::ISODate);
    const QDate dal = QDate::fromString(m_dati.value("dal").toString(), Qt::ISODate);
    const int anno = m_anno ? m_anno : oggi.year();
    const int con = m_con->currentData().toInt();
    QMap<int, QList<qint64>> mesi;
    QMap<int, qint64> totale, finora, meseFinora;
    for (const auto& v : m_dati.value("mesi").toArray()) {
        const auto o = v.toObject();
        auto& riga = mesi[o.value("anno").toInt()];
        riga.resize(12);
        riga[std::clamp(o.value("mese").toInt(), 1, 12) - 1] = o.value("incasso").toInteger();
        totale[o.value("anno").toInt()] += o.value("incasso").toInteger();
    }
    for (const auto& v : m_dati.value("finora").toArray()) {
        const auto o = v.toObject();
        finora[o.value("anno").toInt()] = o.value("incasso").toInteger();
        meseFinora[o.value("anno").toInt()] = o.value("mese_finora").toInteger();
    }
    if (mesi.isEmpty() || !oggi.isValid()) {
        m_titolo->setText(QStringLiteral("Nessuna vendita da confrontare"));
        m_grafico->imposta(0, {}, 0, {});
        m_tabella->setRowCount(0);
        m_nota->hide();
        return;
    }
    if (!mesi.contains(anno))
        mesi[anno] = QList<qint64>(12);
    // Con l'anno in corso da una parte o dall'altra si contano solo i giorni che ci sono in tutti e due
    const bool allaPari = anno == oggi.year() || con == oggi.year();
    const auto valore = [&](int a) { return allaPari ? finora.value(a) : totale.value(a); };
    const QString giorno = oggi.toString(QStringLiteral("dd/MM"));
    QString titolo = QStringLiteral("%1: %2").arg(anno).arg(euroTondo(valore(anno)));
    if (con && valore(con) > 0) {
        const qint64 d = valore(anno) - valore(con);
        titolo += QStringLiteral(", %1 rispetto al %2 (%3%4)").arg(variazione(valore(anno), valore(con))).arg(con)
                      .arg(d >= 0 ? QStringLiteral("+") : QStringLiteral("−"), euroTondo(std::abs(d)));
    }
    m_titolo->setText(titolo);
    QStringList note;
    if (allaPari)
        note << QStringLiteral("Tutti e due gli anni contati fino al %1.").arg(giorno);
    if (allaPari && oggi < QDate::currentDate().addDays(-7))
        note << QStringLiteral("Le vendite nel programma si fermano al %1.").arg(oggi.toString(QStringLiteral("dd/MM/yyyy")));
    // Mesi vuoti da una parte sola (vendite non caricate): la differenza non vuol dire niente
    for (const auto& [vuoto, pieno] : {std::pair{anno, con}, std::pair{con, anno}}) {
        QStringList mancano;
        for (int m = 0; con && m < (allaPari ? oggi.month() : 12); ++m)
            if (mesi.value(vuoto).value(m) == 0 && mesi.value(pieno).value(m) > 0)
                mancano << nomeMese(m + 1).toLower();
        if (!mancano.isEmpty())
            note << QStringLiteral("<b>Attenzione: nel %1 non ci sono vendite in %2, il confronto non è alla pari.</b>")
                        .arg(vuoto).arg(mancano.size() > 3 ? QStringLiteral("%1 mesi").arg(mancano.size()) : mancano.join(QStringLiteral(", ")));
    }
    if (dal.isValid() && dal.dayOfYear() > 7)
        note << QStringLiteral("Le vendite del %1 cominciano dal %2.").arg(dal.year()).arg(dal.toString(QStringLiteral("dd/MM")));
    m_nota->setText(note.join(QLatin1Char(' ')));
    m_nota->setVisible(!note.isEmpty());
    m_grafico->imposta(anno, mesi.value(anno), con, mesi.value(con));

    // Tabella: totali in cima, poi i mesi; prima i due anni a confronto con la differenza, poi gli altri
    QList<int> colonne{anno};
    if (con)
        colonne << con;
    QStringList titoli{QString(), QStringLiteral("%1 €").arg(anno)};
    if (con)
        titoli << QStringLiteral("%1 €").arg(con) << QStringLiteral("Differenza");
    const auto altri = mesi.keys();
    for (auto it = altri.crbegin(); it != altri.crend(); ++it)
        if (!colonne.contains(*it)) {
            colonne << *it;
            titoli << QStringLiteral("%1 €").arg(*it);
        }
    m_tabella->setColumnCount(int(titoli.size()));
    m_tabella->setHorizontalHeaderLabels(titoli);
    m_tabella->setRowCount(allaPari ? 14 : 13);
    int r = 0;
    const auto riga = [&](const QString& nome, bool grassetto, const std::function<qint64(int)>& v, const QString& differenza) {
        QList<QTableWidgetItem*> celle{cella(nome)};
        for (int k = 0; k < colonne.size(); ++k) {
            const qint64 n = v(colonne[k]);
            celle << cella(n ? QLocale(QLocale::Italian).toString((n + (n >= 0 ? 50 : -50)) / 100) : QStringLiteral("—"), true);
            if (k == 1)
                celle << cella(differenza, true);
        }
        for (int c = 0; c < celle.size(); ++c) {
            if (grassetto) {
                QFont f = m_tabella->font();
                f.setBold(true);
                celle[c]->setFont(f);
            }
            m_tabella->setItem(r, c, celle[c]);
        }
        ++r;
    };
    if (allaPari)
        riga(QStringLiteral("Fino al %1").arg(giorno), true, [&](int a) { return finora.value(a); },
             variazione(finora.value(anno), finora.value(con)));
    riga(QStringLiteral("Tutto l'anno"), true, [&](int a) { return totale.value(a); },
         allaPari ? QString() : variazione(totale.value(anno), totale.value(con)));
    for (int m = 0; m < 12; ++m) {
        const bool inCorso = allaPari && m + 1 == oggi.month(), dopo = allaPari && m + 1 > oggi.month();
        QString d = dopo ? QString()
                  : inCorso ? variazione(meseFinora.value(anno), meseFinora.value(con))
                            : variazione(mesi.value(anno).value(m), mesi.value(con).value(m));
        if (inCorso && d != QStringLiteral("—"))
            d += QStringLiteral(" al %1").arg(giorno);
        riga(nomeMese(m + 1), false, [&, m](int a) { return mesi.value(a).value(m); }, d);
    }
    m_tabella->resizeColumnsToContents();
    for (int c = 0; c < m_tabella->columnCount(); ++c)
        m_tabella->setColumnWidth(c, std::max(m_tabella->columnWidth(c) + 12, 84));
}

} // namespace mdr
