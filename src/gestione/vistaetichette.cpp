#include "vistaetichette.h"

#include "comune.h"
#include "stile.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPdfWriter>
#include <QPointer>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace mdr {

namespace {

QString motivoLeggibile(const QString& m)
{
    if (m == QLatin1String("prezzo_cambiato") || m == QLatin1String("prezzo"))
        return QStringLiteral("Prezzo cambiato");
    if (m == QLatin1String("richiesta"))
        return QStringLiteral("Richiesta");
    return m;
}

} // namespace

// Il foglio A4 come uscirà: i posti presi con la loro etichetta, quelli liberi col numero.
class FoglioEtichette : public QWidget {
public:
    explicit FoglioEtichette(QWidget* parent) : QWidget(parent)
    {
        setObjectName("etichette_foglio");
        setMinimumSize(240, 340);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void mostra(const FormatoEtichette& formato, const QList<Etichetta>& etichette, int salta, int foglio)
    {
        m_formato = formato;
        m_etichette = etichette;
        m_salta = salta;
        m_foglio = foglio;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        constexpr double punti = 10;   // per millimetro: i caratteri interi restano proporzionati
        const double scala = std::min(width() / 210.0, height() / 297.0);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate((width() - 210 * scala) / 2, (height() - 297 * scala) / 2);
        p.scale(scala / punti, scala / punti);
        p.setPen(QPen(QColor(150, 150, 150), 4));
        p.setBrush(Qt::white);   // è carta
        p.drawRect(QRectF(0, 0, 210 * punti, 297 * punti));
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < m_formato.perFoglio(); ++i) {
            const QRectF mm = m_formato.posizioneMm(i);
            const QRectF r(mm.left() * punti, mm.top() * punti, mm.width() * punti, mm.height() * punti);
            p.setPen(QPen(QColor(170, 170, 170), 3, Qt::DashLine));
            p.drawRect(r);
            const int quale = m_foglio * m_formato.perFoglio() + i - m_salta;
            if (quale >= 0 && quale < m_etichette.size()) {
                disegnaEtichetta(p, r, m_etichette[quale], punti);
                continue;
            }
            QFont f = p.font();
            f.setPixelSize(std::max(10, int(r.height() * (quale < 0 ? 0.16 : 0.3))));
            p.setFont(f);
            p.setPen(QColor(200, 200, 200));
            p.drawText(r, Qt::AlignCenter, quale < 0 ? QStringLiteral("già usata") : QString::number(i + 1));
        }
    }

private:
    FormatoEtichette m_formato = formatiEtichette().first();
    QList<Etichetta> m_etichette;
    int m_salta = 0;
    int m_foglio = 0;
};

VistaEtichette::VistaEtichette(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);

    // Il foglio, uguale per le due pagine
    m_formato = new QComboBox(this);
    m_formato->setObjectName("etichette_formato");
    for (const auto& f : formatiEtichette())
        m_formato->addItem(f.nome);
    m_formato->addItem(m_suMisura.nome);
    auto* bMisure = new QPushButton(QStringLiteral("Misure…"), this);
    bMisure->setObjectName("etichette_misure");
    bMisure->setProperty("icona_fissa", true);
    bMisure->setToolTip(QStringLiteral("Scrivere larghezza e altezza dell'etichetta: quante ne stanno sul foglio si calcola da solo"));
    bMisure->setFocusPolicy(Qt::NoFocus);
    connect(bMisure, &QPushButton::clicked, this, &VistaEtichette::scegliMisure);
    m_salta = new QSpinBox(this);
    m_salta->setObjectName("etichette_inizio");
    m_salta->setPrefix(QStringLiteral("dalla posizione "));
    m_salta->setToolTip(QStringLiteral("Per riusare un foglio già in parte usato: le posizioni si contano per righe, da sinistra"));
    m_bordi = new QCheckBox(QStringLiteral("Linee per il taglio"), this);
    m_bordi->setObjectName("etichette_linee");
    m_bordi->setChecked(true);
    m_bordi->setToolTip(QStringLiteral("Con la carta normale: si taglia lungo le linee. Con i fogli adesivi già tagliati si toglie"));
    auto* bProva = new QPushButton(style()->standardIcon(QStyle::SP_FileDialogInfoView), QStringLiteral("Pagina di prova…"), this);
    bProva->setObjectName("etichette_prova");
    bProva->setToolTip(QStringLiteral("Contorni numerati del formato scelto, su carta normale: si sovrappongono al foglio "
                                      "adesivo per controllare formato e margini prima di usarlo"));
    connect(bProva, &QPushButton::clicked, this, &VistaEtichette::paginaDiProva);

    // Il cursore resta nel campo del lettore anche dopo aver toccato questi
    for (QWidget* w : {static_cast<QWidget*>(m_formato), static_cast<QWidget*>(m_salta), static_cast<QWidget*>(m_bordi),
                       static_cast<QWidget*>(bProva), static_cast<QWidget*>(m_salta->findChild<QLineEdit*>())})
        w->setFocusPolicy(Qt::NoFocus);

    m_pagine = new QTabWidget(this);
    m_pagine->setObjectName("etichette_pagine");
    m_pagine->addTab(creaPaginaLettura(), QStringLiteral("Passa i prodotti"));
    m_pagine->addTab(creaPaginaDaRifare(), QStringLiteral("Da rifare"));
    layout->addWidget(m_pagine, 1);

    auto* foglio = new QHBoxLayout;
    foglio->addWidget(new QLabel(QStringLiteral("Foglio"), this));
    foglio->addWidget(m_formato, 1);
    foglio->addWidget(bMisure);
    foglio->addWidget(m_salta);
    foglio->addWidget(m_bordi);
    foglio->addWidget(bProva);
    layout->addLayout(foglio);

    auto ricorda = [this](const char* chiave, const QVariant& valore) {
        if (!m_file.isEmpty())
            QSettings(m_file, QSettings::IniFormat).setValue(QLatin1String(chiave), valore);
    };
    auto cambiaFormato = [this] {
        m_salta->setRange(1, formato().perFoglio());
        aggiornaStato();
        aggiornaFoglio();
    };
    connect(m_formato, &QComboBox::currentIndexChanged, this, [this, cambiaFormato, ricorda] {
        cambiaFormato();
        const bool suMisura = m_formato->currentIndex() == formatiEtichette().size();
        ricorda("etichette/formato", suMisura ? QStringLiteral("su misura") : m_formato->currentText());
    });
    connect(m_bordi, &QCheckBox::toggled, this, [ricorda](bool si) { ricorda("etichette/linee", si); });
    connect(m_salta, &QSpinBox::valueChanged, this, [this] {
        aggiornaStato();
        aggiornaFoglio();
    });
    connect(m_pagine, &QTabWidget::currentChanged, this, [this](int i) { (i == 0 ? m_lettore : m_codice)->setFocus(); });
    cambiaFormato();
    messaggioLettura(QStringLiteral("Passare il primo prodotto col lettore."));
}

void VistaEtichette::impostaFileImpostazioni(const QString& file)
{
    const QSettings s(file, QSettings::IniFormat);
    impostaSuMisura(formatoSuMisura(s.value("etichette/larghezza", 105).toDouble(), s.value("etichette/altezza", 48).toDouble(),
                                    s.value("etichette/spazio_colonne", 0).toDouble(), s.value("etichette/spazio_righe", 0).toDouble()));
    const QString scelto = s.value("etichette/formato").toString();
    if (scelto == QLatin1String("su misura"))
        m_formato->setCurrentIndex(int(formatiEtichette().size()));
    else if (const int i = m_formato->findText(scelto); i >= 0)
        m_formato->setCurrentIndex(i);
    m_bordi->setChecked(s.value("etichette/linee", true).toBool());
    m_file = file;
}

FormatoEtichette VistaEtichette::formato() const
{
    const int i = m_formato->currentIndex();
    return i >= 0 && i < formatiEtichette().size() ? formatiEtichette()[i] : m_suMisura;
}

void VistaEtichette::impostaSuMisura(const FormatoEtichette& f)
{
    m_suMisura = f;
    m_formato->setItemText(int(formatiEtichette().size()), f.nome);
}

void VistaEtichette::scegliMisure()
{
    QDialog d(this);
    d.setObjectName("etichette_dialogo_misure");
    d.setWindowTitle(QStringLiteral("Misure dell'etichetta"));
    auto* colonne = new QHBoxLayout(&d);
    colonne->setSpacing(16);
    auto* sinistra = new QVBoxLayout;
    colonne->addLayout(sinistra);
    const auto ora = formato();
    auto* griglia = new QGridLayout;
    griglia->setVerticalSpacing(10);
    sinistra->addLayout(griglia);
    auto misura = [&](int riga, const QString& testo, const char* nome, double minimo, double massimo, double valore) {
        auto* l = new QLabel(testo, &d);
        l->setFont(fontGrande(font(), 12));
        auto* s = new QDoubleSpinBox(&d);
        s->setObjectName(QLatin1String(nome));
        s->setRange(minimo, massimo);
        s->setDecimals(1);
        s->setSuffix(QStringLiteral(" mm"));
        s->setValue(valore);
        s->setFont(fontGrande(font(), 14));
        s->setMinimumHeight(42);
        s->setMinimumWidth(130);
        griglia->addWidget(l, riga, 0);
        griglia->addWidget(s, riga, 1);
        return s;
    };
    auto* larga = misura(0, QStringLiteral("Larghezza"), "misura_larghezza", 20, 210, ora.larghezza);
    auto* alta = misura(1, QStringLiteral("Altezza"), "misura_altezza", 15, 297, ora.altezza);
    griglia->addWidget(nota(QStringLiteral("Solo per i fogli adesivi con uno spazio vuoto tra un'etichetta e l'altra:"), &d), 2, 0, 1, 2);
    auto* traColonne = misura(3, QStringLiteral("Spazio di lato"), "misura_spazio_colonne", 0, 30, ora.spazioOrizzontale);
    auto* traRighe = misura(4, QStringLiteral("Spazio sotto"), "misura_spazio_righe", 0, 30, ora.spazioVerticale);
    auto* quante = new QLabel(&d);
    quante->setObjectName("misura_quante");
    quante->setFont(fontGrande(font(), 15, true));
    sinistra->addWidget(quante);
    auto* avviso = new QLabel(&d);
    avviso->setObjectName("misura_avviso");
    avviso->setWordWrap(true);
    avviso->setStyleSheet(QStringLiteral("color: %1;").arg(coloriAttuali().avviso.name()));
    sinistra->addWidget(avviso);
    sinistra->addStretch();
    auto* tasti = new QHBoxLayout;
    auto* annulla = tastoGrande(QStringLiteral("Annulla"), QStringLiteral("misura_annulla"), 50, {}, &d, 12);
    auto* usa = tastoGrande(QStringLiteral("Usa queste misure"), QStringLiteral("misura_ok"), 50, kVerde, &d, 13);
    tasti->addWidget(annulla, 1);
    tasti->addWidget(usa, 2);
    sinistra->addLayout(tasti);
    connect(annulla, &QPushButton::clicked, &d, &QDialog::reject);
    connect(usa, &QPushButton::clicked, &d, &QDialog::accept);

    auto* foglio = new FoglioEtichette(&d);
    foglio->setMinimumSize(340, 480);
    colonne->addWidget(foglio, 1);
    // Sul foglio i prodotti già passati, o uno d'esempio
    auto prodotti = lette();
    if (prodotti.isEmpty())
        prodotti << Etichetta{QStringLiteral("Prodotto d'esempio 500 ml"), QStringLiteral("1001"), QStringLiteral("8001234567880"),
                              Money::fromCents(1299)};
    auto scelto = [=] { return formatoSuMisura(larga->value(), alta->value(), traColonne->value(), traRighe->value()); };
    auto ricalcola = [=] {
        const auto f = scelto();
        QList<Etichetta> piene;
        for (int i = 0; i < f.perFoglio(); ++i)
            piene << prodotti[i % prodotti.size()];
        foglio->mostra(f, piene, 0, 0);
        quante->setText(QStringLiteral("%1 per foglio (%2 × %3)").arg(f.perFoglio()).arg(f.colonne).arg(f.righe));
        avviso->setText(f.larghezza < kLarghezzaMinimaEan
                            ? QStringLiteral("Etichetta stretta: il lettore potrebbe non leggere il codice a barre.") : QString());
    };
    for (auto* s : {larga, alta, traColonne, traRighe})
        connect(s, &QDoubleSpinBox::valueChanged, &d, ricalcola);
    ricalcola();
    larga->setFocus();
    larga->selectAll();
    if (esegui(d) == QDialog::Accepted) {
        const auto f = scelto();
        impostaSuMisura(f);
        if (!m_file.isEmpty()) {
            QSettings s(m_file, QSettings::IniFormat);
            s.setValue("etichette/larghezza", f.larghezza);
            s.setValue("etichette/altezza", f.altezza);
            s.setValue("etichette/spazio_colonne", f.spazioOrizzontale);
            s.setValue("etichette/spazio_righe", f.spazioVerticale);
        }
        const int suMisura = int(formatiEtichette().size());
        if (m_formato->currentIndex() == suMisura)
            emit m_formato->currentIndexChanged(suMisura);   // stesso posto nell'elenco, misure nuove
        else
            m_formato->setCurrentIndex(suMisura);
    }
    m_lettore->setFocus();
}

void VistaEtichette::apriDaRifare()
{
    m_pagine->setCurrentIndex(1);
}

// ---------------------------------------------------------------------------
// Passa i prodotti
// ---------------------------------------------------------------------------

QWidget* VistaEtichette::creaPaginaLettura()
{
    auto* pagina = new QWidget(this);
    auto* colonne = new QHBoxLayout(pagina);
    colonne->setSpacing(12);
    auto* sinistra = new QVBoxLayout;
    colonne->addLayout(sinistra, 3);

    m_lettore = new QLineEdit(pagina);
    m_lettore->setObjectName("etichette_lettore");
    m_lettore->setPlaceholderText(QStringLiteral("Passare un prodotto, o scrivere il codice e Invio"));
    m_lettore->setFont(fontGrande(font(), 15));
    m_lettore->setMinimumHeight(46);
    connect(m_lettore, &QLineEdit::returnPressed, this, &VistaEtichette::leggiProdotto);
    sinistra->addWidget(m_lettore);
    m_conto = new QLabel(pagina);
    m_conto->setObjectName("etichette_conto");
    m_conto->setFont(fontGrande(font(), 15, true));
    m_conto->setWordWrap(true);
    sinistra->addWidget(m_conto);
    m_esito = new QLabel(pagina);
    m_esito->setObjectName("etichette_esito");
    m_esito->setFont(fontGrande(font(), 12));
    m_esito->setWordWrap(true);
    sinistra->addWidget(m_esito);

    m_tabellaLette = new QTableWidget(0, 5, pagina);
    m_tabellaLette->setObjectName("etichette_lette");
    m_tabellaLette->setHorizontalHeaderLabels({QStringLiteral("Descrizione"), QStringLiteral("Prezzo €"),
                                               QStringLiteral("Numero"), QStringLiteral("Copie"), QString()});
    m_tabellaLette->verticalHeader()->hide();
    m_tabellaLette->setSelectionMode(QAbstractItemView::NoSelection);
    m_tabellaLette->setFocusPolicy(Qt::NoFocus);
    m_tabellaLette->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tabellaLette->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int colonna : {3, 4})   // selettore delle copie e tasto per togliere
        m_tabellaLette->horizontalHeader()->setSectionResizeMode(colonna, QHeaderView::Fixed);
    m_tabellaLette->setColumnWidth(3, 70);
    m_tabellaLette->setColumnWidth(4, 44);
    sinistra->addWidget(m_tabellaLette, 1);

    auto* tasti = new QHBoxLayout;
    m_svuota = tastoGrande(QStringLiteral("Svuota"), QStringLiteral("etichette_svuota"), 50, {}, pagina, 12);
    m_pdfLette = tastoGrande(QStringLiteral("Salva PDF…"), QStringLiteral("etichette_pdf_lette"), 50, {}, pagina, 12);
    m_stampaLette = tastoGrande(QStringLiteral("Stampa"), QStringLiteral("etichette_stampa_lette"), 50, kVerde, pagina, 14);
    tasti->addWidget(m_svuota, 1);
    tasti->addWidget(m_pdfLette, 1);
    tasti->addWidget(m_stampaLette, 2);
    sinistra->addLayout(tasti);
    connect(m_svuota, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Etichette"), QStringLiteral("Togliere tutti i prodotti dall'elenco?"))
            != QMessageBox::Yes)
            return;
        m_lette.clear();
        mostraLette();
        messaggioLettura(QStringLiteral("Elenco svuotato."));
        m_lettore->setFocus();
    });
    connect(m_pdfLette, &QPushButton::clicked, this, [this] { salvaInPdf(lette(), m_esito); });
    connect(m_stampaLette, &QPushButton::clicked, this, &VistaEtichette::stampaLette);

    auto* destra = new QVBoxLayout;
    colonne->addLayout(destra, 2);
    m_foglio = new FoglioEtichette(pagina);
    destra->addWidget(m_foglio, 1);
    auto* sfoglia = new QHBoxLayout;
    m_foglioPrima = tastoGrande(QStringLiteral("◀"), QStringLiteral("etichette_foglio_prima"), 34, {}, pagina, 11);
    m_foglioDopo = tastoGrande(QStringLiteral("▶"), QStringLiteral("etichette_foglio_dopo"), 34, {}, pagina, 11);
    m_numeroFoglio = new QLabel(pagina);
    m_numeroFoglio->setObjectName("etichette_numero_foglio");
    m_numeroFoglio->setAlignment(Qt::AlignCenter);
    sfoglia->addWidget(m_foglioPrima);
    sfoglia->addWidget(m_numeroFoglio, 1);
    sfoglia->addWidget(m_foglioDopo);
    destra->addLayout(sfoglia);
    connect(m_foglioPrima, &QPushButton::clicked, this, [this] { --m_foglioVisto; aggiornaFoglio(); });
    connect(m_foglioDopo, &QPushButton::clicked, this, [this] { ++m_foglioVisto; aggiornaFoglio(); });
    return pagina;
}

void VistaEtichette::messaggioLettura(const QString& testo, bool errore)
{
    m_esito->setStyleSheet(errore ? QStringLiteral("color: %1; font-weight: bold;").arg(coloriAttuali().pericolo.name()) : QString());
    m_esito->setText(testo);
    if (errore)
        QApplication::beep();   // chi passa i prodotti non guarda sempre lo schermo
}

void VistaEtichette::leggiProdotto()
{
    const QString codice = m_lettore->text().trimmed();
    m_lettore->clear();   // subito pronto per il prossimo
    if (codice.isEmpty())
        return;
    m_codaLettura << codice;
    prossimaLettura();
}

void VistaEtichette::prossimaLettura()
{
    if (m_cerco || m_codaLettura.isEmpty())
        return;
    m_cerco = true;
    const QString codice = m_codaLettura.takeFirst();
    QPointer<VistaEtichette> io(this);
    auto finito = [io] {
        io->m_cerco = false;
        io->prossimaLettura();
    };
    cercaArticoloServer(m_client, codice, this, [io, codice, finito](std::optional<QJsonObject> a, const QString& errore) {
        if (!io)
            return;
        if (!a) {
            io->messaggioLettura(errore.isEmpty() ? QStringLiteral("Prodotto non trovato: %1").arg(codice) : errore, true);
            finito();
            return;
        }
        const QString id = a->value("id").toString();
        Etichetta e;
        e.descrizione = a->value("descrizione").toString();
        e.codice = a->value("codice").toString();
        e.prezzo = Money::fromCents(a->value("prezzo_vendita").toInteger());
        e.unita = a->value("unita").toString(QStringLiteral("PZ"));
        if (!moduliEan(codice).isEmpty()) {   // quello appena letto sulla confezione
            e.barcode = codice;
            io->aggiungiLetto(id, e);
            finito();
            return;
        }
        io->m_client.leggi(QStringLiteral("articoli_barcode?select=barcode&articolo_id=eq.%1&order=barcode").arg(id),
                           [io, id, e, finito](const RispostaServer& r) mutable {
            if (!io)
                return;
            if (!r.ok()) {
                io->messaggioLettura(r.errore, true);
                finito();
                return;
            }
            const auto righe = r.json().array();
            for (const auto& v : righe)
                if (e.barcode.isEmpty() && !moduliEan(v.toObject().value("barcode").toString()).isEmpty())
                    e.barcode = v.toObject().value("barcode").toString();
            io->aggiungiLetto(id, e);
            finito();
        });
    });
}

void VistaEtichette::aggiungiLetto(const QString& articoloId, const Etichetta& e)
{
    int riga = 0;
    while (riga < m_lette.size() && m_lette[riga].articoloId != articoloId)
        ++riga;
    if (riga < m_lette.size()) {
        m_lette[riga].copie = std::min(99, m_lette[riga].copie + 1);
        messaggioLettura(QStringLiteral("%1: c'era già, ora %2 copie").arg(e.descrizione).arg(m_lette[riga].copie));
    } else {
        m_lette << Letto{articoloId, e, 1};
        messaggioLettura(e.barcode.isEmpty()
                             ? QStringLiteral("%1  %2 — senza codice a barre: sull'etichetta va il codice %3")
                                   .arg(e.descrizione, euro(e.prezzo), e.codice)
                             : QStringLiteral("%1  %2").arg(e.descrizione, euro(e.prezzo)));
    }
    m_foglioVisto = std::numeric_limits<int>::max();   // l'ultimo foglio, dove è finita
    mostraLette();
    m_tabellaLette->scrollToItem(m_tabellaLette->item(riga, 0));
}

QList<Etichetta> VistaEtichette::lette() const
{
    QList<Etichetta> out;
    for (const auto& l : m_lette)
        for (int c = 0; c < l.copie; ++c)
            out << l.etichetta;
    return out;
}

void VistaEtichette::mostraLette()
{
    m_tabellaLette->setRowCount(0);
    m_tabellaLette->setRowCount(int(m_lette.size()));
    for (int i = 0; i < m_lette.size(); ++i) {
        const auto& l = m_lette[i];
        m_tabellaLette->setItem(i, 0, cella(l.etichetta.descrizione));
        m_tabellaLette->setItem(i, 1, cella(l.etichetta.prezzo.toString(), true));
        m_tabellaLette->setItem(i, 2, cella(l.etichetta.barcode.isEmpty() ? l.etichetta.codice : l.etichetta.barcode));
        auto* copie = new QSpinBox(m_tabellaLette);
        copie->setRange(1, 99);
        copie->setValue(l.copie);
        copie->setFrame(false);
        connect(copie, &QSpinBox::valueChanged, this, [this, id = l.articoloId](int n) {
            for (auto& x : m_lette)
                if (x.articoloId == id)
                    x.copie = n;
            aggiornaFoglio();
        });
        // Senza cursore: altrimenti il prodotto letto dopo aver toccato le frecce finirebbe qui come numero
        copie->setFocusPolicy(Qt::NoFocus);
        if (auto* scritta = copie->findChild<QLineEdit*>()) {
            scritta->setReadOnly(true);
            scritta->setFocusPolicy(Qt::NoFocus);
        }
        m_tabellaLette->setCellWidget(i, 3, copie);
        auto* togli = new QPushButton(QStringLiteral("✕"), m_tabellaLette);
        togli->setObjectName(QStringLiteral("etichette_togli_%1").arg(i));
        togli->setProperty("icona_fissa", true);
        togli->setFlat(true);
        togli->setFocusPolicy(Qt::NoFocus);
        togli->setToolTip(QStringLiteral("Togli dall'elenco"));
        connect(togli, &QPushButton::clicked, this, [this, id = l.articoloId] {
            m_lette.removeIf([&](const Letto& x) { return x.articoloId == id; });
            QTimer::singleShot(0, this, [this] { mostraLette(); });   // il tasto toccato è nella tabella che si rifà
            m_lettore->setFocus();
        });
        m_tabellaLette->setCellWidget(i, 4, togli);
    }
    aggiornaFoglio();
}

void VistaEtichette::aggiornaFoglio()
{
    const auto f = formato();
    const int salta = m_salta->value() - 1;
    const auto elenco = lette();
    const int posti = int(elenco.size()) + salta;
    const int fogli = std::max(1, (posti + f.perFoglio() - 1) / f.perFoglio());
    m_foglioVisto = std::clamp(m_foglioVisto, 0, fogli - 1);
    m_foglio->mostra(f, elenco, salta, m_foglioVisto);
    m_numeroFoglio->setText(QStringLiteral("Foglio %1 di %2").arg(m_foglioVisto + 1).arg(fogli));
    m_foglioPrima->setEnabled(m_foglioVisto > 0);
    m_foglioDopo->setEnabled(m_foglioVisto < fogli - 1);
    const int sullUltimo = posti - (fogli - 1) * f.perFoglio();
    const QString quale = fogli > 1 ? QStringLiteral("Foglio %1: ").arg(fogli) : QString();
    m_conto->setText(sullUltimo == f.perFoglio()
                         ? QStringLiteral("%1pieno, %2 su %2. Si può stampare.").arg(quale.isEmpty() ? QStringLiteral("Foglio ") : quale).arg(sullUltimo)
                         : QStringLiteral("%1%2 su %3").arg(quale).arg(sullUltimo).arg(f.perFoglio()));
    for (auto* b : {m_svuota, m_pdfLette, m_stampaLette})
        b->setEnabled(!elenco.isEmpty());
}

void VistaEtichette::stampaLette()
{
    const auto elenco = lette();
    if (elenco.isEmpty())
        return;
    if (QPrinterInfo::availablePrinterNames().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Etichette"),
                             QStringLiteral("Su questo PC non c'è nessuna stampante.\nSi può usare «Salva PDF…» e stampare da un altro PC."));
        return;
    }
    QPrinter stampante(QPrinter::HighResolution);
    stampante.setFullPage(true);
    stampante.setPageSize(QPageSize(QPageSize::A4));
    stampante.setDocName(QStringLiteral("Etichette prezzi"));
    QPrintDialog d(&stampante, this);
    d.setWindowTitle(QStringLiteral("Stampa le etichette"));
    if (d.exec() != QDialog::Accepted)
        return;
    const int fogli = stampaEtichette(stampante, formato(), elenco,
                                      m_salta->value() - 1, m_bordi->isChecked());
    messaggioLettura(fogli == 1 ? QStringLiteral("Mandato in stampa 1 foglio.") : QStringLiteral("Mandati in stampa %1 fogli.").arg(fogli));
    if (QMessageBox::question(this, QStringLiteral("Etichette"),
                              QStringLiteral("Le etichette sono uscite bene?\n\nCon «Sì» l'elenco si svuota, pronto per il prossimo foglio."))
        == QMessageBox::Yes) {
        toglieDaRifare();
        m_lette.clear();
        m_salta->setValue(1);
        mostraLette();
    }
    m_lettore->setFocus();
}

void VistaEtichette::toglieDaRifare()
{
    QJsonArray ids;
    for (const auto& v : std::as_const(m_righe))
        for (const auto& l : std::as_const(m_lette))
            if (v.toObject().value("articolo_id").toString() == l.articoloId)
                ids.append(v.toObject().value("id"));
    if (ids.isEmpty())
        return;
    QPointer<VistaEtichette> io(this);
    m_client.rpc(QStringLiteral("segna_etichette_stampate"), {{"p_ids", ids}}, [io](const RispostaServer&) {
        if (io)
            io->aggiorna();   // se non è riuscito restano "da rifare": si segnano da lì
    });
}

// ---------------------------------------------------------------------------
// Da rifare
// ---------------------------------------------------------------------------

QWidget* VistaEtichette::creaPaginaDaRifare()
{
    auto* pagina = new QWidget(this);
    auto* layout = new QVBoxLayout(pagina);
    auto* barra = new QHBoxLayout;
    m_codice = new QLineEdit(this);
    m_codice->setObjectName("etichette_codice");
    m_codice->setPlaceholderText(QStringLiteral("Codice o barcode di un articolo da aggiungere"));
    m_codice->setClearButtonEnabled(true);
    auto* aggiungi = new QPushButton(style()->standardIcon(QStyle::SP_FileIcon), QStringLiteral("Aggiungi"), this);
    auto* tutte = new QPushButton(QStringLiteral("Spunta tutte"), this);
    auto* nessuna = new QPushButton(QStringLiteral("Nessuna"), this);
    auto* ricarica = pulsanteAggiorna(this);
    barra->addWidget(m_codice, 1);
    barra->addWidget(aggiungi);
    barra->addSpacing(16);
    barra->addWidget(tutte);
    barra->addWidget(nessuna);
    barra->addWidget(ricarica);
    layout->addLayout(barra);

    m_tabella = new QTableWidget(0, NumeroColonne, this);
    m_tabella->setObjectName("etichette_tabella");
    m_tabella->setHorizontalHeaderLabels({QString(), QStringLiteral("Codice"), QStringLiteral("Descrizione"),
                                          QStringLiteral("Prezzo €"), QStringLiteral("Barcode"), QStringLiteral("Motivo"),
                                          QStringLiteral("Richiesta"), QStringLiteral("Copie")});
    m_tabella->verticalHeader()->hide();
    m_tabella->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tabella->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tabella->horizontalHeader()->setSectionResizeMode(Descrizione, QHeaderView::Stretch);
    m_tabella->horizontalHeader()->setSectionResizeMode(Copie, QHeaderView::Fixed);   // il selettore delle copie
    m_tabella->setColumnWidth(Copie, 64);
    layout->addWidget(m_tabella, 1);

    auto* bAnteprima = new QPushButton(style()->standardIcon(QStyle::SP_FileDialogContentsView), QStringLiteral("Anteprima e stampa…"), this);
    bAnteprima->setObjectName("etichette_stampa");
    auto* bPdf = new QPushButton(style()->standardIcon(QStyle::SP_DialogSaveButton), QStringLiteral("Salva PDF…"), this);
    auto* bStampate = new QPushButton(style()->standardIcon(QStyle::SP_DialogApplyButton), QStringLiteral("Segna come stampate"), this);
    bStampate->setToolTip(QStringLiteral("Toglie dall'elenco le etichette spuntate (anche senza stamparle)"));
    auto* pulsanti = new QHBoxLayout;
    pulsanti->addStretch();
    pulsanti->addWidget(bAnteprima);
    pulsanti->addWidget(bPdf);
    pulsanti->addWidget(bStampate);
    layout->addLayout(pulsanti);
    m_stato = new QLabel(this);
    m_stato->setObjectName("etichette_stato");
    layout->addWidget(m_stato);

    connect(m_codice, &QLineEdit::returnPressed, this, &VistaEtichette::aggiungiArticolo);
    connect(aggiungi, &QPushButton::clicked, this, &VistaEtichette::aggiungiArticolo);
    connect(ricarica, &QPushButton::clicked, this, &VistaEtichette::aggiorna);
    auto spunta = [this](bool si) {
        {
            const QSignalBlocker blocca(m_tabella);
            for (int i = 0; i < m_tabella->rowCount(); ++i)
                m_tabella->item(i, Scelta)->setCheckState(si ? Qt::Checked : Qt::Unchecked);
        }
        aggiornaStato();
    };
    connect(tutte, &QPushButton::clicked, this, [spunta] { spunta(true); });
    connect(nessuna, &QPushButton::clicked, this, [spunta] { spunta(false); });
    connect(m_tabella, &QTableWidget::itemChanged, this, &VistaEtichette::aggiornaStato);
    connect(bAnteprima, &QPushButton::clicked, this, &VistaEtichette::anteprima);
    connect(bPdf, &QPushButton::clicked, this, &VistaEtichette::salvaPdf);
    connect(bStampate, &QPushButton::clicked, this, [this] { segnaStampate(true); });
    return pagina;
}

void VistaEtichette::aggiorna()
{
    if (m_pagine->currentIndex() == 0)
        m_lettore->setFocus();   // pronti a passare i prodotti
    QPointer<VistaEtichette> io(this);
    m_client.leggi(QStringLiteral("v_etichette_da_stampare?order=richiesta_at"), [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->m_stato->setText(QStringLiteral("Errore: %1").arg(r.errore));
            return;
        }
        io->mostra(r.json().array());
    });
}

void VistaEtichette::mostra(const QJsonArray& righe)
{
    m_righe = righe;
    const QSignalBlocker blocca(m_tabella);
    m_tabella->setRowCount(int(righe.size()));
    for (int i = 0; i < righe.size(); ++i) {
        const auto e = righe[i].toObject();
        auto* scelta = new QTableWidgetItem;
        scelta->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        scelta->setCheckState(Qt::Checked);
        m_tabella->setItem(i, Scelta, scelta);
        m_tabella->setItem(i, Codice, cella(e.value("codice").toString()));
        m_tabella->setItem(i, Descrizione, cella(e.value("descrizione").toString()));
        m_tabella->setItem(i, Prezzo, cella(Money::fromCents(e.value("prezzo_vendita").toInteger()).toString(), true));
        const QString barcode = e.value("barcode").toString();
        auto* b = cella(barcode);
        if (!barcode.isEmpty() && moduliEan(barcode).isEmpty())
            b->setToolTip(QStringLiteral("Non è un EAN: sull'etichetta va il codice"));
        m_tabella->setItem(i, Barcode, b);
        m_tabella->setItem(i, Motivo, cella(motivoLeggibile(e.value("motivo").toString())));
        const auto quando = QDateTime::fromString(e.value("richiesta_at").toString(), Qt::ISODateWithMs).toLocalTime();
        m_tabella->setItem(i, Richiesta, cella(QStringLiteral("%1 %2").arg(quando.toString("dd/MM HH:mm"),
                                                                             e.value("richiesta_da").toString())));
        auto* copie = new QSpinBox(m_tabella);
        copie->setRange(1, 99);
        copie->setFrame(false);
        connect(copie, &QSpinBox::valueChanged, this, &VistaEtichette::aggiornaStato);
        m_tabella->setCellWidget(i, Copie, copie);
    }
    m_pagine->setTabText(1, righe.isEmpty() ? QStringLiteral("Da rifare") : QStringLiteral("Da rifare (%1)").arg(righe.size()));
    aggiornaStato();
    emit cambiato(int(righe.size()));
}

QList<Etichetta> VistaEtichette::scelte() const
{
    QList<Etichetta> out;
    for (int i = 0; i < m_tabella->rowCount(); ++i) {
        if (m_tabella->item(i, Scelta)->checkState() != Qt::Checked)
            continue;
        const auto e = m_righe[i].toObject();
        Etichetta et;
        et.descrizione = e.value("descrizione_breve").toString().isEmpty() ? e.value("descrizione").toString()
                                                                           : e.value("descrizione_breve").toString();
        et.codice = e.value("codice").toString();
        et.barcode = e.value("barcode").toString();
        et.prezzo = Money::fromCents(e.value("prezzo_vendita").toInteger());
        et.unita = e.value("unita").toString(QStringLiteral("PZ"));
        const int copie = qobject_cast<QSpinBox*>(m_tabella->cellWidget(i, Copie))->value();
        for (int c = 0; c < copie; ++c)
            out << et;
    }
    return out;
}

QList<qint64> VistaEtichette::idScelte() const
{
    QList<qint64> out;
    for (int i = 0; i < m_tabella->rowCount(); ++i)
        if (m_tabella->item(i, Scelta)->checkState() == Qt::Checked)
            out << m_righe[i].toObject().value("id").toInteger();
    return out;
}

void VistaEtichette::aggiornaStato()
{
    const int n = int(scelte().size());
    const auto f = formato();
    const int posti = n + m_salta->value() - 1;
    const int fogli = n == 0 ? 0 : (posti + f.perFoglio() - 1) / f.perFoglio();
    m_stato->setText(m_righe.isEmpty() ? QStringLiteral("Nessuna etichetta da stampare.")
                                       : QStringLiteral("%1 da stampare, %2 spuntate (con le copie: %3 etichette, %4 fogli)")
                                             .arg(m_righe.size()).arg(idScelte().size()).arg(n).arg(fogli));
}

void VistaEtichette::aggiungiArticolo()
{
    const QString codice = m_codice->text().trimmed();
    if (codice.isEmpty())
        return;
    QPointer<VistaEtichette> io(this);
    cercaArticoloServer(m_client, codice, this, [io, codice](std::optional<QJsonObject> a, const QString& errore) {
        if (!io)
            return;
        if (!a) {
            io->m_stato->setText(errore.isEmpty() ? QStringLiteral("Articolo %1 non trovato").arg(codice) : errore);
            return;
        }
        io->m_client.rpc(QStringLiteral("richiedi_etichetta"), {{"p_articolo_id", a->value("id").toString()}},
                         [io](const RispostaServer& r) {
            if (!io)
                return;
            if (!r.ok()) {
                mostraErroreServer(io, QStringLiteral("Etichette"), r);
                return;
            }
            io->m_codice->clear();
            io->aggiorna();
        });
    });
}

void VistaEtichette::anteprima()
{
    const auto etichette = scelte();
    if (etichette.isEmpty())
        return;
    QPrinter stampante(QPrinter::HighResolution);
    stampante.setFullPage(true);   // le misure dei fogli partono dall'angolo della pagina
    QPrintPreviewDialog d(&stampante, this);
    d.setWindowTitle(QStringLiteral("Etichette — anteprima"));
    d.resize(900, 700);
    const auto f = formato();
    const int salta = m_salta->value() - 1;
    const bool bordi = m_bordi->isChecked();
    connect(&d, &QPrintPreviewDialog::paintRequested, this, [&](QPrinter* p) {
        stampaEtichette(*p, f, etichette, salta, bordi);
    });
    if (d.exec() == QDialog::Accepted)
        segnaStampate(true);
}

void VistaEtichette::paginaDiProva()
{
    QPrinter stampante(QPrinter::HighResolution);
    stampante.setFullPage(true);
    QPrintPreviewDialog d(&stampante, this);
    d.setWindowTitle(QStringLiteral("Etichette — pagina di prova"));
    d.resize(900, 700);
    const auto f = formato();
    connect(&d, &QPrintPreviewDialog::paintRequested, this, [&](QPrinter* p) { stampaProvaFoglio(*p, f); });
    d.exec();
}

void VistaEtichette::salvaPdf()
{
    if (salvaInPdf(scelte(), m_stato))
        segnaStampate(true);
}

bool VistaEtichette::salvaInPdf(const QList<Etichetta>& etichette, QLabel* esito)
{
    if (etichette.isEmpty())
        return false;
    const QString file = QFileDialog::getSaveFileName(
        this, QStringLiteral("Salva le etichette"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            + QStringLiteral("/etichette-%1.pdf").arg(QDate::currentDate().toString("yyyyMMdd")),
        QStringLiteral("PDF (*.pdf)"));
    if (file.isEmpty())
        return false;
    QPdfWriter pdf(file);
    pdf.setResolution(1200);   // barre di pixel interi senza perdere larghezza
    pdf.setTitle(QStringLiteral("Etichette prezzi"));
    pdf.setCreator(QStringLiteral("Mondo del Risparmio"));
    const int fogli = stampaEtichette(pdf, formato(), etichette,
                                      m_salta->value() - 1, m_bordi->isChecked());
    esito->setText(QStringLiteral("Salvato %1 (%2 fogli)").arg(file).arg(fogli));
    return true;
}

void VistaEtichette::segnaStampate(bool chiedi)
{
    const auto ids = idScelte();
    if (ids.isEmpty())
        return;
    if (chiedi && QMessageBox::question(this, QStringLiteral("Etichette"),
                                        QStringLiteral("Segnare come stampate le %1 etichette spuntate?\n"
                                                       "Escono dall'elenco.").arg(ids.size()))
                      != QMessageBox::Yes)
        return;
    QJsonArray elenco;
    for (const auto id : ids)
        elenco.append(id);
    QPointer<VistaEtichette> io(this);
    m_client.rpc(QStringLiteral("segna_etichette_stampate"), {{"p_ids", elenco}}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, QStringLiteral("Etichette"), r);
            return;
        }
        io->aggiorna();
    });
}

} // namespace mdr
