#include "dialogocassa.h"

#include "comune.h"
#include "core/codicefiscale.h"
#include "stile.h"
#include "tastierino.h"

#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QTextEdit>
#include <QVBoxLayout>

namespace mdr {

namespace {

QPushButton* bottone(const QString& testo, const char* nome, QWidget* parent, bool verde = false)
{
    auto* b = new QPushButton(testo, parent);
    b->setObjectName(QLatin1String(nome));
    b->setMinimumHeight(56);
    b->setAutoDefault(false);
    b->setFocusPolicy(Qt::NoFocus);
    b->setFont(fontGrande(b->font(), 13, true));
    if (verde)
        b->setStyleSheet(QStringLiteral("QPushButton { background: #2e7d32; color: white; font-weight: bold; }"
                                        "QPushButton:disabled { background: palette(button); color: palette(mid); }"));
    return b;
}

QLineEdit* campo(const char* nome, int punti, QWidget* parent)
{
    auto* c = new QLineEdit(parent);
    c->setObjectName(QLatin1String(nome));
    c->setFont(fontGrande(c->font(), punti));
    c->setMinimumHeight(48);
    return c;
}

// Solo cifre: gli importi si scrivono in centesimi, come sul tastierino della cassa
void soloCifre(QLineEdit* c)
{
    c->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,8}")), c));
}

QLabel* etichetta(const char* nome, int punti, QWidget* parent)
{
    auto* l = new QLabel(parent);
    l->setObjectName(QLatin1String(nome));
    l->setWordWrap(true);
    l->setFont(fontGrande(l->font(), punti, true));
    return l;
}

QString rosso()
{
    return QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name());
}

struct Voce {
    QString nome;
    QString valore;   // vuoto: titolo
    bool forte = false;
};

QList<Voce> voci(const RiepilogoAzzeramento& r)
{
    QList<Voce> v{{QStringLiteral("Scontrini (%1)").arg(r.vendite), r.totaleVendite.toString()},
                  {QStringLiteral("Resi (%1)").arg(r.resi), (-r.totaleResi).toString()}};
    if (r.annullate > 0)
        v.append({QStringLiteral("Annullati (%1)").arg(r.annullate), r.totaleAnnullate.toString()});
    if (r.annulliDiPrima > 0)
        v.append({QStringLiteral("Annulli di prima (%1)").arg(r.annulliDiPrima), (-r.totaleAnnulliDiPrima).toString()});
    v.append({QStringLiteral("Totale venduto"), r.netto().toString(), true});
    v.append({QStringLiteral("Incassi"), {}, true});
    for (auto it = r.perPagamento.cbegin(); it != r.perPagamento.cend(); ++it)
        v.append({nomePagamento(it.key()), it.value().toString()});
    v.append({QStringLiteral("Cassetto"), {}, true});
    v.append({QStringLiteral("Fondo cassa"), r.fondi.toString()});
    v.append({QStringLiteral("Contanti incassati"), r.perPagamento.value(TipoPagamento::Contanti).toString()});
    v.append({QStringLiteral("Prelievi"), (-r.prelievi).toString()});
    if (!r.rimborsi.isZero())
        v.append({QStringLiteral("Annulli di altri giorni"), (-r.rimborsi).toString()});
    v.append({QStringLiteral("Nel cassetto"), r.contantiCassetto().toString(), true});
    return v;
}

} // namespace

// ---------------------------------------------------------------------------
// Fondo cassa e prelievo
// ---------------------------------------------------------------------------

DialogoMovimento::DialogoMovimento(const QString& tipo, Money nelCassetto, QWidget* parent)
    : QDialog(parent)
    , m_prelievo(tipo == QLatin1String("prelievo"))
    , m_nelCassetto(nelCassetto)
{
    const QString titolo = m_prelievo ? QStringLiteral("Prelievo") : QStringLiteral("Fondo cassa");
    setWindowTitle(titolo);
    setMinimumSize(720, 560);
    auto* layout = new QVBoxLayout(this);
    auto* spiega = etichetta("movimento_spiega", 13, this);
    spiega->setText(m_prelievo ? QStringLiteral("Prelievo: soldi tolti dal cassetto")
                               : QStringLiteral("Fondo cassa: soldi messi nel cassetto"));
    layout->addWidget(spiega);
    auto* colonne = new QHBoxLayout;
    colonne->setSpacing(12);
    layout->addLayout(colonne, 1);

    auto* sinistra = new QVBoxLayout;
    colonne->addLayout(sinistra, 1);
    m_importo = etichetta("movimento_importo", 28, this);
    m_importo->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sinistra->addWidget(m_importo);
    auto* tagli = new QGridLayout;
    int i = 0;
    for (int e : {5, 10, 20, 50, 100, 200}) {
        auto* b = bottone(QStringLiteral("+ € %1").arg(e), "", this);
        b->setObjectName(QStringLiteral("movimento_piu_%1").arg(e));
        connect(b, &QPushButton::clicked, this, [this, e] {
            const auto cent = importo().cents() + e * 100;
            if (cent <= 99999999)
                m_cifre->setText(QString::number(cent));
            m_cifre->setFocus();
        });
        tagli->addWidget(b, i / 2, i % 2);
        ++i;
    }
    sinistra->addLayout(tagli);
    sinistra->addWidget(nota(QStringLiteral("Nel cassetto dovrebbero esserci %1").arg(euro(nelCassetto)), this));
    m_motivo = campo("movimento_motivo", 12, this);
    m_motivo->setPlaceholderText(QStringLiteral("Motivo (si può lasciare vuoto)"));
    m_motivo->setMaxLength(60);
    sinistra->addWidget(m_motivo);
    m_avviso = etichetta("movimento_avviso", 11, this);
    m_avviso->setStyleSheet(rosso());
    sinistra->addWidget(m_avviso);
    sinistra->addStretch();

    auto* destra = new QVBoxLayout;
    colonne->addLayout(destra, 1);
    m_cifre = campo("movimento_cifre", 18, this);
    m_cifre->setPlaceholderText(QStringLiteral("2000 = € 20,00"));
    m_cifre->setAlignment(Qt::AlignRight);
    soloCifre(m_cifre);
    destra->addWidget(m_cifre);
    destra->addWidget(new Tastierino({m_cifre}, this, 60), 1);

    auto* sotto = new QHBoxLayout;
    auto* annulla = bottone(QStringLiteral("Torna alla cassa"), "movimento_annulla", this);
    m_ok = bottone(m_prelievo ? QStringLiteral("Registra il prelievo") : QStringLiteral("Registra il fondo"), "movimento_ok", this, true);
    sotto->addWidget(annulla, 1);
    sotto->addWidget(m_ok, 2);
    layout->addLayout(sotto);
    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_cifre, &QLineEdit::textChanged, this, &DialogoMovimento::aggiorna);
    connect(m_cifre, &QLineEdit::returnPressed, m_ok, &QPushButton::click);
    m_cifre->setFocus();
    aggiorna();
}

Money DialogoMovimento::importo() const
{
    return Money::fromCents(m_cifre->text().toLongLong());
}

QString DialogoMovimento::motivo() const
{
    return m_motivo->text().simplified();
}

void DialogoMovimento::aggiorna()
{
    const bool troppo = m_prelievo && importo() > m_nelCassetto;
    m_importo->setText(euro(importo()));
    m_avviso->setText(troppo ? QStringLiteral("È più di quanto risulta nel cassetto. Se il fondo di stamattina non è "
                                              "stato registrato, registrarlo prima.")
                             : QString());
    m_ok->setEnabled(importo() > Money() && !troppo);
}

// ---------------------------------------------------------------------------
// Rapporto di cassa
// ---------------------------------------------------------------------------

QStringList righeRapporto(const RiepilogoAzzeramento& r, const QString& terminale, const QDateTime& quando,
                          std::optional<Money> contati)
{
    constexpr int colonne = 32;
    auto due = [](const QString& a, const QString& b) {
        return a.left(colonne - int(b.size()) - 1) + b.rightJustified(colonne - std::min(int(a.size()), colonne - int(b.size()) - 1));
    };
    QStringList out{QStringLiteral("RAPPORTO DI CASSA"), QStringLiteral("NON FISCALE"),
                    due(terminale, quando.toString(QStringLiteral("dd/MM/yyyy HH:mm"))),
                    QStringLiteral("Chiusura n. %1").arg(r.azzeramento), QString(colonne, QLatin1Char('-'))};
    for (const auto& v : voci(r))
        out << (v.valore.isEmpty() ? v.nome.toUpper() : due(v.forte ? v.nome.toUpper() : v.nome, v.valore));
    if (contati) {
        out << due(QStringLiteral("Contati"), contati->toString())
            << due(QStringLiteral("DIFFERENZA"), (*contati - r.contantiCassetto()).toString());
    }
    if (!r.movimenti.isEmpty())
        out << QString(colonne, QLatin1Char('-'));
    for (const auto& m : r.movimenti) {
        out << due(QStringLiteral("%1 %2").arg(m.dataOra.toLocalTime().toString(QStringLiteral("HH:mm")), m.nome()),
                   (m.tipo == QLatin1String("fondo") ? m.importo : -m.importo).toString());
        if (!m.motivo.isEmpty())
            out << QStringLiteral("  ") + m.motivo.left(colonne - 2);
    }
    return out;
}

DialogoRapporto::DialogoRapporto(OperazioniCassa& op, const ArchivioLocale& archivio, QWidget* parent)
    : QDialog(parent)
    , m_op(op)
    , m_archivio(archivio)
{
    setWindowTitle(QStringLiteral("Rapporto di cassa"));
    setMinimumSize(860, 620);
    auto* layout = new QVBoxLayout(this);
    auto* colonne = new QHBoxLayout;
    colonne->setSpacing(12);
    layout->addLayout(colonne, 1);
    m_testo = new QTextEdit(this);
    m_testo->setObjectName("rapporto_testo");
    m_testo->setReadOnly(true);
    m_testo->setFocusPolicy(Qt::NoFocus);
    m_testo->setFont(fontGrande(m_testo->font(), 12));
    colonne->addWidget(m_testo, 3);

    auto* destra = new QVBoxLayout;
    colonne->addLayout(destra, 2);
    auto* titolo = etichetta("rapporto_conta", 13, this);
    titolo->setText(QStringLiteral("Contanti contati nel cassetto"));
    destra->addWidget(titolo);
    m_contati = campo("rapporto_contati", 18, this);
    m_contati->setAlignment(Qt::AlignRight);
    m_contati->setPlaceholderText(QStringLiteral("2000 = € 20,00"));
    soloCifre(m_contati);
    destra->addWidget(m_contati);
    m_differenza = etichetta("rapporto_differenza", 13, this);
    m_differenza->setMinimumHeight(52);
    destra->addWidget(m_differenza);
    destra->addWidget(new Tastierino({m_contati}, this, 56), 1);

    m_esito = etichetta("rapporto_esito", 11, this);
    layout->addWidget(m_esito);
    auto* sotto = new QHBoxLayout;
    auto* chiudi = bottone(QStringLiteral("Torna alla cassa"), "rapporto_chiudi", this);
    m_turno = bottone(QString(), "rapporto_turno", this);
    auto* stampa = bottone(QStringLiteral("Stampa"), "rapporto_stampa", this, true);
    sotto->addWidget(chiudi, 1);
    sotto->addWidget(m_turno, 1);
    sotto->addWidget(stampa, 1);
    layout->addLayout(sotto);
    connect(chiudi, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_turno, &QPushButton::clicked, this, [this] {
        m_precedente = !m_precedente;
        m_contati->clear();
        aggiorna();
    });
    connect(m_contati, &QLineEdit::textChanged, this, &DialogoRapporto::aggiorna);
    connect(stampa, &QPushButton::clicked, this, [this] {
        const auto r = m_precedente ? m_op.riepilogo(m_op.riepilogo().azzeramento - 1) : m_op.riepilogo();
        const auto e = m_op.rt().stampaNonFiscale(righeRapporto(r, m_op.terminale(), QDateTime::currentDateTime(), contati()));
        m_esito->setStyleSheet(e.ok ? QString() : rosso());
        m_esito->setText(e.ok ? QStringLiteral("Rapporto stampato (documento non fiscale)")
                              : QStringLiteral("Non stampato: %1").arg(e.errore));
    });
    m_contati->setFocus();
    aggiorna();
}

std::optional<Money> DialogoRapporto::contati() const
{
    return m_contati->text().isEmpty() ? std::nullopt : std::optional(Money::fromCents(m_contati->text().toLongLong()));
}

void DialogoRapporto::aggiorna()
{
    const int adesso = m_op.riepilogo().azzeramento;
    const auto r = m_op.riepilogo(m_precedente ? adesso - 1 : adesso);
    m_turno->setText(m_precedente ? QStringLiteral("Vedi quello di adesso") : QStringLiteral("Prima dell'ultima\nchiusura Z"));
    m_turno->setEnabled(adesso > 1);
    QString t = QStringLiteral("<b>%1</b><table width='100%' cellspacing='0' cellpadding='3'>")
                    .arg(m_precedente ? QStringLiteral("Prima dell'ultima chiusura Z (n. %1)").arg(r.azzeramento)
                                      : QStringLiteral("Dall'ultima chiusura Z a adesso"));
    auto riga = [&t](const QString& a, const QString& b, bool forte) {
        const QString modello = forte ? QStringLiteral("<b>%1</b>") : QStringLiteral("%1");
        t += QStringLiteral("<tr><td>%1</td><td align='right'>%2</td></tr>")
                 .arg(modello.arg(a.toHtmlEscaped()), modello.arg(b.toHtmlEscaped()));
    };
    for (const auto& v : voci(r)) {
        if (v.valore.isEmpty())
            t += QStringLiteral("<tr><td colspan='2'><hr></td></tr>");
        riga(v.nome, v.valore, v.forte);
    }
    if (!r.movimenti.isEmpty())
        t += QStringLiteral("<tr><td colspan='2'><hr><b>Fondo e prelievi</b></td></tr>");
    for (const auto& m : r.movimenti) {
        QStringList nome{m.dataOra.toLocalTime().toString(QStringLiteral("HH:mm")), m.nome()};
        if (!m.motivo.isEmpty())
            nome << QStringLiteral("(%1)").arg(m.motivo);
        if (const auto o = m_archivio.operatorePerId(m.operatore))
            nome << QStringLiteral("- %1").arg(o->nome);
        riga(nome.join(QLatin1Char(' ')), (m.tipo == QLatin1String("fondo") ? m.importo : -m.importo).toString(), false);
    }
    m_testo->setHtml(t + QStringLiteral("</table>"));
    m_esito->clear();

    const auto c = contati();
    const Money d = c ? *c - r.contantiCassetto() : Money();
    m_differenza->setStyleSheet(d.isZero() ? QString() : rosso());
    m_differenza->setText(!c           ? QStringLiteral("Scrivere quanto c'è davvero, per vedere se torna")
                          : d.isZero() ? QStringLiteral("%1: torna").arg(euro(*c))
                          : d < Money() ? QStringLiteral("%1: mancano %2").arg(euro(*c), euro(-d))
                                        : QStringLiteral("%1: ci sono %2 in più").arg(euro(*c), euro(d)));
}

// ---------------------------------------------------------------------------
// Codice lotteria
// ---------------------------------------------------------------------------

DialogoLotteria::DialogoLotteria(const QString& attuale, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Codice lotteria"));
    auto* layout = new QVBoxLayout(this);
    auto* spiega = etichetta("lotteria_spiega", 12, this);
    spiega->setText(QStringLiteral("Leggere il codice dal telefono del cliente, o scriverlo: 8 lettere e numeri.\n"
                                   "Vale solo pagando tutto con carta o bancomat, da 1 euro in su."));
    layout->addWidget(spiega);
    m_codice = campo("lotteria_codice", 20, this);
    m_codice->setMaxLength(16);
    m_codice->setText(attuale);
    m_codice->selectAll();
    layout->addWidget(m_codice);
    m_errore = etichetta("lotteria_errore", 11, this);
    m_errore->setStyleSheet(rosso());
    layout->addWidget(m_errore);
    auto* tasti = new QHBoxLayout;
    tasti->addWidget(new TastieraLettere(m_codice, this), 3);
    tasti->addWidget(new Tastierino({m_codice}, this, 48), 1);
    layout->addLayout(tasti);
    auto* sotto = new QHBoxLayout;
    auto* annulla = bottone(QStringLiteral("Torna alla cassa"), "lotteria_annulla", this);
    auto* ok = bottone(QStringLiteral("Metti sullo scontrino"), "lotteria_ok", this, true);
    sotto->addWidget(annulla, 1);
    sotto->addWidget(ok, 2);
    layout->addLayout(sotto);
    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &DialogoLotteria::accept);
    connect(m_codice, &QLineEdit::returnPressed, this, &DialogoLotteria::accept);
    // Sempre maiuscolo, come lo mostra il telefono (la tastiera a schermo mette le minuscole)
    connect(m_codice, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_errore->clear();
        if (t != t.toUpper()) {
            const int p = m_codice->cursorPosition();
            m_codice->setText(t.toUpper());
            m_codice->setCursorPosition(p);
        }
    });
    m_codice->setFocus();
}

QString DialogoLotteria::codice() const
{
    return normalizzaCodiceFiscale(m_codice->text());   // maiuscolo, senza spazi né trattini
}

void DialogoLotteria::accept()
{
    if (!codice().isEmpty() && !codiceLotteriaValido(codice())) {
        m_errore->setText(QStringLiteral("Il codice lotteria ha 8 fra lettere e numeri: ricontrollarlo (o lasciare vuoto)."));
        return;
    }
    QDialog::accept();
}

// ---------------------------------------------------------------------------
// Merce a peso
// ---------------------------------------------------------------------------

DialogoPeso::DialogoPeso(const Articolo& a, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Quantità"));
    setMinimumWidth(520);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(10);
    auto* nome = etichetta("peso_articolo", 16, this);
    nome->setText(QStringLiteral("%1\n%2 al %3").arg(a.descrizione, euro(a.prezzoVendita), nomeUnita(a.unita)));
    layout->addWidget(nome);
    m_quanto = campo("peso_valore", 24, this);
    m_quanto->setAlignment(Qt::AlignRight);
    m_quanto->setPlaceholderText(QStringLiteral("%1, es. 0,350").arg(nomeUnita(a.unita)));
    layout->addWidget(m_quanto);
    auto* totale = etichetta("peso_totale", 16, this);
    layout->addWidget(totale);
    layout->addWidget(new Tastierino({m_quanto}, this, 60, true), 1);
    auto* sotto = new QHBoxLayout;
    auto* annulla = bottone(QStringLiteral("Torna alla cassa"), "peso_annulla", this);
    auto* ok = bottone(QStringLiteral("Metti nello scontrino"), "peso_ok", this, true);
    sotto->addWidget(annulla, 1);
    sotto->addWidget(ok, 2);
    layout->addLayout(sotto);
    auto ricalcola = [this, totale, ok, prezzo = a.prezzoVendita] {
        const auto q = quantita();
        ok->setEnabled(q.has_value());
        totale->setText(q ? QStringLiteral("Totale %1").arg(euro(prezzo * *q)) : QStringLiteral("Totale —"));
    };
    connect(m_quanto, &QLineEdit::textChanged, this, ricalcola);
    connect(m_quanto, &QLineEdit::returnPressed, ok, &QPushButton::click);
    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    ricalcola();
    m_quanto->setFocus();
}

std::optional<Quantita> DialogoPeso::quantita() const
{
    const auto q = Quantita::parse(m_quanto->text());
    return q && *q > Quantita() ? q : std::nullopt;
}

// ---------------------------------------------------------------------------
// Codice fiscale
// ---------------------------------------------------------------------------

DialogoCodiceFiscale::DialogoCodiceFiscale(const QString& spiegazione, const QString& attuale, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Codice fiscale del cliente"));
    auto* layout = new QVBoxLayout(this);
    auto* spiega = etichetta("cf_spiega", 13, this);
    spiega->setText(spiegazione);
    layout->addWidget(spiega);
    m_codice = campo("cf_codice", 22, this);
    m_codice->setMaxLength(24);   // con spazi o trattini: si tolgono
    m_codice->setText(attuale);
    m_codice->selectAll();
    layout->addWidget(m_codice);
    m_errore = etichetta("cf_errore", 13, this);
    m_errore->setStyleSheet(rosso());
    layout->addWidget(m_errore);
    auto* tasti = new QHBoxLayout;
    tasti->addWidget(new TastieraLettere(m_codice, this), 3);
    tasti->addWidget(new Tastierino({m_codice}, this, 48), 1);
    layout->addLayout(tasti);
    auto* sotto = new QHBoxLayout;
    auto* annulla = bottone(QStringLiteral("Torna alla cassa"), "cf_annulla", this);
    auto* ok = bottone(QStringLiteral("Metti sullo scontrino"), "cf_ok", this, true);
    sotto->addWidget(annulla, 1);
    sotto->addWidget(ok, 2);
    layout->addLayout(sotto);
    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &DialogoCodiceFiscale::accept);
    connect(m_codice, &QLineEdit::returnPressed, this, &DialogoCodiceFiscale::accept);
    // Vuoto è una scelta: il tasto lo dice, così non sembra di aver messo un codice
    auto aggiorna = [this, ok] {
        m_errore->clear();
        ok->setText(codice().isEmpty() ? QStringLiteral("Senza codice fiscale") : QStringLiteral("Metti sullo scontrino"));
        const QString t = m_codice->text();
        if (t != t.toUpper()) {
            const int p = m_codice->cursorPosition();
            m_codice->setText(t.toUpper());
            m_codice->setCursorPosition(p);
        }
    };
    connect(m_codice, &QLineEdit::textChanged, this, aggiorna);
    aggiorna();
    m_codice->setFocus();
}

QString DialogoCodiceFiscale::codice() const
{
    return normalizzaCodiceFiscale(m_codice->text());
}

void DialogoCodiceFiscale::accept()
{
    if (!codice().isEmpty() && !codiceFiscaleValido(codice())) {
        m_errore->setText(QStringLiteral("Codice non valido (%1 caratteri): 16 per il codice fiscale, 11 cifre per la partita IVA.")
                              .arg(codice().size()));
        return;
    }
    QDialog::accept();
}

// ---------------------------------------------------------------------------
// Articolo libero
// ---------------------------------------------------------------------------

DialogoArticoloLibero::DialogoArticoloLibero(const QList<Reparto>& reparti, std::optional<Money> prezzo, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Articolo libero"));
    setMinimumWidth(960);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(8);
    auto* campi = new QGridLayout;
    auto metti = [&](const char* nome, const QString& scritta, const QString& esempio, int colonna, int larga) {
        auto* e = etichetta("", 12, this);
        e->setText(scritta);
        auto* c = campo(nome, 18, this);
        c->setPlaceholderText(esempio);
        campi->addWidget(e, 0, colonna);
        campi->addWidget(c, 1, colonna);
        campi->setColumnStretch(colonna, larga);
        connect(c, &QLineEdit::textChanged, this, &DialogoArticoloLibero::ricalcola);
        return c;
    };
    m_descrizione = metti("libero_descrizione", QStringLiteral("Descrizione (facoltativa)"), QStringLiteral("es. Secchio blu"), 0, 5);
    m_prezzo = metti("libero_prezzo", QStringLiteral("Prezzo"), QStringLiteral("es. 2,50"), 1, 2);
    m_quantita = metti("libero_quantita", QStringLiteral("Quantità"), {}, 2, 2);
    m_descrizione->setMaxLength(38);
    layout->addLayout(campi);

    // Reparti da toccare: le scritte si accorciano, l'IVA c'è sempre
    auto* griglia = new QGridLayout;
    griglia->setSpacing(6);
    m_reparti = new QButtonGroup(this);
    const int perRiga = reparti.size() <= 5 ? std::max(1, int(reparti.size())) : 6;
    for (int i = 0; i < reparti.size(); ++i) {
        const auto& r = reparti[i];
        const QString iva = r.iva.natura.isEmpty() ? QStringLiteral("IVA %1%").arg(r.iva.basisPoints / 100.0, 0, 'f', r.iva.basisPoints % 100 ? 1 : 0)
                                                   : r.iva.natura;
        const QString nome = QStringLiteral("%1 %2").arg(r.numero).arg(r.descrizione);
        auto* b = bottone(QStringLiteral("%1\n%2").arg(nome.size() > 16 ? nome.left(15) + QStringLiteral("…") : nome, iva), "", this);
        b->setObjectName(QStringLiteral("libero_reparto_%1").arg(r.numero));
        b->setToolTip(r.descrizione);
        b->setFont(fontGrande(b->font(), 11, true));
        b->setMinimumWidth(60);
        b->setCheckable(true);
        b->setChecked(i == 0);
        m_reparti->addButton(b, r.numero);
        griglia->addWidget(b, i / perRiga, i % perRiga);
    }
    layout->addLayout(griglia);

    auto* tasti = new QHBoxLayout;
    tasti->setSpacing(12);
    tasti->addWidget(new TastieraLettere({m_descrizione}, this), 3);
    // I numeri vanno nell'ultimo campo toccato, le lettere sempre nella descrizione
    tasti->addWidget(new Tastierino({m_prezzo, m_quantita, m_descrizione}, this, 46, true), 1);
    layout->addLayout(tasti, 1);

    auto* sotto = new QHBoxLayout;
    m_totale = etichetta("libero_totale", 15, this);
    auto* annulla = bottone(QStringLiteral("Torna alla cassa"), "libero_annulla", this);
    m_ok = bottone(QStringLiteral("Metti nello scontrino"), "libero_ok", this, true);
    sotto->addWidget(m_totale, 3);
    sotto->addWidget(annulla, 2);
    sotto->addWidget(m_ok, 3);
    layout->addLayout(sotto);
    connect(annulla, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
    for (auto* c : {m_descrizione, m_prezzo, m_quantita})
        connect(c, &QLineEdit::returnPressed, m_ok, &QPushButton::click);
    if (prezzo)
        m_prezzo->setText(prezzo->toString());
    m_quantita->setText(QStringLiteral("1"));
    ricalcola();
    (prezzo ? m_descrizione : m_prezzo)->setFocus();
}

void DialogoArticoloLibero::ricalcola()
{
    if (!m_ok)
        return;
    const auto p = this->prezzo();
    const auto q = quantita();
    m_ok->setEnabled(p && q && m_reparti->checkedId() >= 0);
    m_totale->setText(p && q ? QStringLiteral("Totale %1").arg(euro(*p * *q)) : QStringLiteral("Totale —"));
}

QString DialogoArticoloLibero::descrizione() const
{
    return m_descrizione->text().simplified();
}

std::optional<Money> DialogoArticoloLibero::prezzo() const
{
    const auto p = Money::parse(m_prezzo->text());
    return p && *p > Money() ? p : std::nullopt;
}

std::optional<Quantita> DialogoArticoloLibero::quantita() const
{
    const auto q = Quantita::parse(m_quantita->text());
    return q && *q > Quantita() ? q : std::nullopt;
}

int DialogoArticoloLibero::reparto() const
{
    return m_reparti->checkedId();
}

} // namespace mdr
