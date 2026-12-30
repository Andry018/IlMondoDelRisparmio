#include "cercaovunque.h"

#include "comune.h"
#include "core/quantita.h"
#include "stile.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

namespace mdr {

namespace {

constexpr int kTipo = Qt::UserRole, kRiga = Qt::UserRole + 1;

QString giornoDi(const QJsonValue& v)
{
    return QDate::fromString(v.toString().left(10), Qt::ISODate).toString(QStringLiteral("dd/MM/yyyy"));
}

} // namespace

CercaOvunque::CercaOvunque(ClientServer& client, QWidget* sopra, QWidget* parent)
    : QWidget(parent)
    , m_client(client)
{
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(10, 5, 10, 3);
    m_testo = new QLineEdit(this);
    m_testo->setObjectName("cerca_ovunque");
    m_testo->setPlaceholderText(QStringLiteral("Cerca articoli, clienti, fatture, scontrini, un importo o una data   (F3)"));
    m_testo->setClearButtonEnabled(true);
    m_testo->setMinimumHeight(30);
    m_testo->setMaxLength(100);
    m_testo->addAction(iconaMenu(QStringLiteral("cerca"), coloriAttuali().testoSecondario, 32), QLineEdit::LeadingPosition);
    m_testo->installEventFilter(this);
    l->addWidget(m_testo);
    m_lista = new QListWidget(sopra);
    m_lista->setObjectName("cerca_risultati");
    m_lista->setFocusPolicy(Qt::NoFocus);   // si continua a scrivere nella casella
    m_lista->setIconSize(QSize(20, 20));
    m_lista->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_lista->setTextElideMode(Qt::ElideRight);
    m_lista->setStyleSheet(QStringLiteral("QListWidget { border: 1px solid %1; border-radius: 8px; padding: 4px; }"
                                          "QListWidget::item { padding: 0 8px; border-radius: 5px; }"
                                          "QListWidget::item:selected { background: %2; color: %3; }")
                               .arg(coloriAttuali().primario.name(), coloriAttuali().primarioTenue.name(), coloriAttuali().testo.name()));
    m_lista->hide();
    connect(m_lista, &QListWidget::itemClicked, this, &CercaOvunque::apri);
    m_ritardo = new QTimer(this);
    m_ritardo->setSingleShot(true);
    m_ritardo->setInterval(250);
    connect(m_ritardo, &QTimer::timeout, this, &CercaOvunque::cerca);
    connect(m_testo, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_apriPrimo = false;
        ++m_richiesta;   // la risposta di prima non serve più
        m_cercato.clear();
        if (t.trimmed().size() < 2) {
            m_ritardo->stop();
            m_lista->hide();
        } else {
            m_ritardo->start();
        }
    });
    sopra->installEventFilter(this);
}

QDate CercaOvunque::giornoScritto(const QString& testo, const QDate& oggi)
{
    static const QRegularExpression re(QStringLiteral("^(\\d{1,2})[/.-](\\d{1,2})(?:[/.-](\\d{4}|\\d{2}))?$"));
    const auto m = re.match(testo.trimmed());
    if (!m.hasMatch())
        return {};
    const QString a = m.captured(3);
    // Senza anno solo con la barra: "42-8" è uno scontrino, "12.50" un importo
    if (a.isEmpty() && !testo.contains(QLatin1Char('/')))
        return {};
    int anno = a.isEmpty() ? oggi.year() : a.size() == 2 ? 2000 + a.toInt() : a.toInt();
    QDate g(anno, m.captured(2).toInt(), m.captured(1).toInt());
    if (a.isEmpty() && g.isValid() && g > oggi)
        g = g.addYears(-1);
    return g.isValid() && g <= oggi ? g : QDate();
}

void CercaOvunque::vaiAllaCasella()
{
    m_testo->setFocus();
    m_testo->selectAll();
}

void CercaOvunque::pulisci()
{
    m_testo->clear();
    m_lista->hide();
}

void CercaOvunque::cerca()
{
    m_ritardo->stop();
    const QString testo = m_testo->text().trimmed();
    if (testo.size() < 2)
        return;
    if (const QDate g = giornoScritto(testo); g.isValid()) {
        m_lista->clear();
        m_cercato = testo;
        aggiungi(QStringLiteral("Scontrini"), QStringLiteral("giorno"), QStringLiteral("vendite"),
                 {{QStringLiteral("Tutti gli scontrini di %1").arg(QLocale(QLocale::Italian).toString(g, QStringLiteral("dddd d MMMM yyyy"))),
                   {{"giorno", g.toString(Qt::ISODate)}}}});
        posiziona();
        if (m_apriPrimo)
            apri(m_lista->currentItem());
        return;
    }
    const int numero = ++m_richiesta;
    QPointer<CercaOvunque> io(this);
    m_client.rpc(QStringLiteral("cerca_ovunque"), {{"p_testo", testo}}, [io, numero, testo](const RispostaServer& r) {
        if (!io || numero != io->m_richiesta)
            return;
        if (!r.ok()) {
            io->messaggio(QStringLiteral("Ricerca non riuscita: %1").arg(r.errore));
            return;
        }
        io->m_cercato = testo;
        io->mostra(r.json().object());
    });
}

void CercaOvunque::messaggio(const QString& testo)
{
    m_lista->clear();
    auto* v = new QListWidgetItem(testo, m_lista);
    v->setFlags(Qt::NoItemFlags);
    v->setSizeHint(QSize(0, 38));
    posiziona();
}

void CercaOvunque::aggiungi(const QString& titolo, const QString& tipo, const QString& icona,
                            const QList<QPair<QString, QJsonObject>>& voci)
{
    if (voci.isEmpty())
        return;
    auto* t = new QListWidgetItem(titolo, m_lista);
    t->setFlags(Qt::NoItemFlags);
    t->setSizeHint(QSize(0, 26));
    t->setForeground(coloriAttuali().testoSecondario);
    QFont f = m_lista->font();
    f.setBold(true);
    t->setFont(f);
    for (const auto& [testo, riga] : voci) {
        auto* v = new QListWidgetItem(iconaMenu(icona, coloriAttuali().primario, 40), testo, m_lista);
        v->setSizeHint(QSize(0, 36));
        v->setData(kTipo, tipo);
        v->setData(kRiga, riga);
        v->setToolTip(testo);
        if (!m_lista->currentItem() || m_lista->currentItem()->data(kTipo).toString().isEmpty())
            m_lista->setCurrentItem(v);   // Invio apre il primo
    }
}

void CercaOvunque::mostra(const QJsonObject& trovati)
{
    m_lista->clear();
    const auto voci = [&](const char* chiave, const std::function<QString(const QJsonObject&)>& testo) {
        QList<QPair<QString, QJsonObject>> v;
        for (const auto& r : trovati.value(QLatin1String(chiave)).toArray())
            v.append({testo(r.toObject()), r.toObject()});
        return v;
    };
    const auto unisci = [](QStringList parti) {
        parti.removeAll(QString());
        return parti.join(QStringLiteral("  ·  "));
    };
    const auto importo = [](const QJsonObject& r, const char* campo) {
        return euro(Money::fromCents(r.value(QLatin1String(campo)).toInteger()));
    };
    aggiungi(QStringLiteral("Articoli"), QStringLiteral("articolo"), QStringLiteral("articoli"), voci("articoli", [&](const QJsonObject& r) {
        return unisci({r.value("descrizione").toString(), r.value("codice").toString(), importo(r, "prezzo_vendita"),
                       QStringLiteral("giacenza %1").arg(Quantita::fromMillesimi(r.value("giacenza").toInteger()).toString()),
                       r.value("attivo").toBool(true) ? QString() : QStringLiteral("disattivato")});
    }));
    aggiungi(QStringLiteral("Clienti"), QStringLiteral("cliente"), QStringLiteral("clienti"), voci("clienti", [&](const QJsonObject& r) {
        return unisci({r.value("nome_completo").toString(), r.value("partita_iva").toString(), r.value("comune").toString()});
    }));
    aggiungi(QStringLiteral("Fornitori"), QStringLiteral("fornitore"), QStringLiteral("fornitori"), voci("fornitori", [&](const QJsonObject& r) {
        return unisci({r.value("ragione_sociale").toString(), r.value("partita_iva").toString(), r.value("comune").toString()});
    }));
    aggiungi(QStringLiteral("Fatture"), QStringLiteral("fattura"), QStringLiteral("fatture"), voci("fatture", [&](const QJsonObject& r) {
        return unisci({QStringLiteral("%1 del %2").arg(r.value("numero").toString(), giornoDi(r.value("data"))), r.value("controparte").toString(),
                       importo(r, "totale"), r.value("direzione").toString() == QLatin1String("ricevuta") ? QStringLiteral("ricevuta") : QString()});
    }));
    aggiungi(QStringLiteral("Scontrini"), QStringLiteral("scontrino"), QStringLiteral("vendite"), voci("scontrini", [&](const QJsonObject& r) {
        const auto quando = QDateTime::fromString(r.value("data_ora").toString(), Qt::ISODateWithMs).toLocalTime();
        const int n = r.value("rt_numero").toInt();
        return unisci({quando.toString(QStringLiteral("dd/MM/yyyy HH:mm")), importo(r, "totale"),
                       n ? QStringLiteral("n. %1-%2").arg(r.value("rt_azzeramento").toInt(), 4, 10, QLatin1Char('0')).arg(n, 4, 10, QLatin1Char('0')) : QString(),
                       r.value("stato").toString() == QLatin1String("annullata") ? QStringLiteral("annullato")
                       : r.value("tipo").toString() == QLatin1String("reso") ? QStringLiteral("reso") : QString()});
    }));
    if (m_lista->count() == 0) {
        m_apriPrimo = false;
        messaggio(QStringLiteral("Nessun risultato"));
        return;
    }
    posiziona();
    if (m_apriPrimo)
        apri(m_lista->currentItem());
}

void CercaOvunque::posiziona()
{
    auto* sopra = m_lista->parentWidget();
    const QPoint sotto = m_testo->mapTo(sopra, QPoint(0, m_testo->height() + 2));
    int alto = 12;
    for (int i = 0; i < m_lista->count(); ++i)
        alto += m_lista->item(i)->sizeHint().height();
    m_lista->setGeometry(sotto.x(), sotto.y(), std::min(m_testo->width(), 860), std::min(alto, sopra->height() - sotto.y() - 10));
    m_lista->show();
    m_lista->raise();
}

void CercaOvunque::apri(QListWidgetItem* voce)
{
    m_apriPrimo = false;
    if (!voce || voce->data(kTipo).toString().isEmpty())
        return;
    const QString tipo = voce->data(kTipo).toString();
    const QJsonObject riga = voce->data(kRiga).toJsonObject();
    pulisci();
    emit scelto(tipo, riga);
}

bool CercaOvunque::eventFilter(QObject* o, QEvent* e)
{
    if (o == m_lista->parentWidget()) {
        if (e->type() == QEvent::Resize && m_lista->isVisible())
            QTimer::singleShot(0, this, [this] {
                if (m_lista->isVisible())
                    posiziona();
            });
        return false;
    }
    if (o != m_testo)
        return false;
    if (e->type() == QEvent::FocusOut) {
        m_lista->hide();
    } else if (e->type() == QEvent::FocusIn && m_lista->count() > 0 && !m_cercato.isEmpty()
               && m_cercato == m_testo->text().trimmed()) {
        posiziona();
    } else if (e->type() == QEvent::KeyPress) {
        const int tasto = static_cast<QKeyEvent*>(e)->key();
        if (tasto == Qt::Key_Escape) {
            pulisci();
            return true;
        }
        if (tasto == Qt::Key_Return || tasto == Qt::Key_Enter) {
            if (m_lista->isVisible() && m_cercato == m_testo->text().trimmed()) {
                apri(m_lista->currentItem());
            } else if (m_testo->text().trimmed().size() >= 2) {
                m_apriPrimo = true;   // il lettore di barcode manda Invio prima della risposta
                cerca();
            }
            return true;
        }
        if ((tasto == Qt::Key_Down || tasto == Qt::Key_Up) && m_lista->isVisible()) {
            const int passo = tasto == Qt::Key_Down ? 1 : -1;
            for (int r = m_lista->currentRow() + passo; r >= 0 && r < m_lista->count(); r += passo)
                if (m_lista->item(r)->flags() & Qt::ItemIsSelectable) {
                    m_lista->setCurrentRow(r);
                    break;
                }
            return true;
        }
    }
    return false;
}

} // namespace mdr
