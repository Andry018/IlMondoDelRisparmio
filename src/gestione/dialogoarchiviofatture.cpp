#include "dialogoarchiviofatture.h"

#include "archiviofatture.h"
#include "comune.h"
#include "tabellaserver.h"
#include "vistaserver.h"

#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <memory>

namespace mdr {

namespace {

QString tipoBreve(const QString& td)
{
    if (td == QLatin1String("TD01") || td == QLatin1String("TD24") || td == QLatin1String("TD25"))
        return QStringLiteral("Fattura");
    if (td == QLatin1String("TD04"))
        return QStringLiteral("Nota di credito");
    if (td == QLatin1String("TD05"))
        return QStringLiteral("Nota di debito");
    return td;
}

// Stato di un caricamento in corso (un file alla volta, per non saturare il server).
struct Caricamento {
    QStringList file;
    QString fonte;
    int prossimo = 0;
    int importate = 0;
    int presenti = 0;
    int scartate = 0;
    int errori = 0;
    QStringList dettagli;   // file scartati o in errore (i primi)
};

} // namespace

DialogoArchivioFatture::DialogoArchivioFatture(ClientServer& client, QWidget* parent, int anno)
    : QDialog(parent)
    , m_client(client)
{
    setWindowTitle(QStringLiteral("Archivio fatture storiche"));
    resize(1100, 640);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(nota(QStringLiteral(
        "Fatture elettroniche di prima del nuovo gestionale, caricate dai file di Aruba o di SystemApp. "
        "Solo da consultare: non vengono reinviate e non entrano nei totali."), this));

    auto* barra = new QHBoxLayout;
    m_cerca = new QLineEdit(this);
    m_cerca->setObjectName("cerca_storiche");
    m_cerca->setPlaceholderText(QStringLiteral("Cerca numero, cliente o fornitore, partita IVA…"));
    m_cerca->setClearButtonEnabled(true);
    barra->addWidget(m_cerca, 1);
    m_direzione = new QComboBox(this);
    m_direzione->addItem(QStringLiteral("Emesse e ricevute"), QString());
    m_direzione->addItem(QStringLiteral("Emesse"), QStringLiteral("emessa"));
    m_direzione->addItem(QStringLiteral("Ricevute"), QStringLiteral("ricevuta"));
    barra->addWidget(m_direzione);
    m_anno = new QComboBox(this);
    m_anno->setObjectName("anno_storiche");
    m_anno->addItem(QStringLiteral("Tutti gli anni"), 0);
    for (int a = QDate::currentDate().year(); a >= 2019; --a)
        m_anno->addItem(QString::number(a), a);
    m_anno->setCurrentIndex(std::max(0, m_anno->findData(anno)));
    barra->addWidget(m_anno);
    auto* importa = new QPushButton(QStringLiteral("Carica fatture…"), this);
    importa->setObjectName("carica_storiche");
    importa->setVisible(anno == 0);
    barra->addWidget(importa);
    layout->addLayout(barra);

    m_tabella = new TabellaServer({
        {"data", QStringLiteral("Data"), ColonnaServer::Data},
        {"numero", QStringLiteral("Numero")},
        {"tipo_documento", QStringLiteral("Tipo"), ColonnaServer::Testo,
         [](const QJsonObject& r) { return tipoBreve(r.value("tipo_documento").toString()); }},
        {"direzione", QStringLiteral("Emessa/ricevuta"), ColonnaServer::Testo,
         [](const QJsonObject& r) {
             const QString d = r.value("direzione").toString();
             return d == QLatin1String("emessa") ? QStringLiteral("Emessa")
                    : d == QLatin1String("ricevuta") ? QStringLiteral("Ricevuta") : QStringLiteral("—");
         }},
        {"controparte", QStringLiteral("Cliente / fornitore")},
        {"imponibile", QStringLiteral("Imponibile €"), ColonnaServer::Euro},
        {"imposta", QStringLiteral("IVA €"), ColonnaServer::Euro},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
        {"fonte", QStringLiteral("Da"), ColonnaServer::Testo,
         [](const QJsonObject& r) {
             const QString f = r.value("fonte").toString();
             return f == QLatin1String("aruba") ? QStringLiteral("Aruba")
                    : f == QLatin1String("systemapp") ? QStringLiteral("SystemApp") : f;
         }},
    }, this);
    m_tabella->setObjectName("fatture_storiche");
    m_tabella->testoVuoto = QStringLiteral("Nessuna fattura nell'archivio: \"Carica fatture…\" per aggiungerle");
    layout->addWidget(m_tabella, 1);

    m_avanzamento = new QLabel(this);
    m_avanzamento->setObjectName("avanzamento_storiche");
    layout->addWidget(m_avanzamento);

    auto* pulsanti = new QHBoxLayout;
    m_vedi = new QPushButton(QStringLiteral("Vedi / stampa…"), this);
    m_salva = new QPushButton(QStringLiteral("Salva XML…"), this);
    pulsanti->addWidget(m_vedi);
    pulsanti->addWidget(m_salva);
    pulsanti->addStretch();
    auto* chiudi = new QDialogButtonBox(QDialogButtonBox::Close, this);
    pulsanti->addWidget(chiudi);
    layout->addLayout(pulsanti);

    auto* attesa = new QTimer(this);   // ricerca dopo una pausa nella digitazione
    attesa->setSingleShot(true);
    attesa->setInterval(350);
    connect(m_cerca, &QLineEdit::textChanged, attesa, qOverload<>(&QTimer::start));
    connect(attesa, &QTimer::timeout, this, &DialogoArchivioFatture::aggiorna);
    connect(m_direzione, &QComboBox::currentIndexChanged, this, &DialogoArchivioFatture::aggiorna);
    connect(m_anno, &QComboBox::currentIndexChanged, this, &DialogoArchivioFatture::aggiorna);
    connect(importa, &QPushButton::clicked, this, &DialogoArchivioFatture::scegliCartella);
    connect(m_vedi, &QPushButton::clicked, this, &DialogoArchivioFatture::mostra);
    connect(m_salva, &QPushButton::clicked, this, &DialogoArchivioFatture::salvaXml);
    connect(m_tabella, &TabellaServer::attivata, this, &DialogoArchivioFatture::mostra);
    connect(chiudi, &QDialogButtonBox::rejected, this, &QDialog::reject);
    aggiorna();
}

void DialogoArchivioFatture::trova(const QString& testo, const QString& id)
{
    m_cerca->setText(testo);
    m_tabella->scegliAllArrivo(QStringLiteral("id"), id);
    aggiorna();
}

void DialogoArchivioFatture::aggiorna()
{
    QStringList filtri;
    if (const QString d = m_direzione->currentData().toString(); !d.isEmpty())
        filtri << QStringLiteral("direzione=eq.%1").arg(d);
    if (const int a = m_anno->currentData().toInt(); a > 0)
        filtri << QStringLiteral("data=gte.%1-01-01").arg(a) << QStringLiteral("data=lte.%1-12-31").arg(a);
    QString cerca = m_cerca->text().trimmed();
    cerca.remove(QRegularExpression(QStringLiteral("[(),*\"\\\\]")));   // caratteri speciali di PostgREST
    if (!cerca.isEmpty()) {
        const QString t = QString::fromUtf8(QUrl::toPercentEncoding(QStringLiteral("*%1*").arg(cerca)));
        filtri << QStringLiteral("or=(numero.ilike.%1,cedente.ilike.%1,cessionario.ilike.%1,cedente_id.ilike.%1,"
                                 "cessionario_id.ilike.%1)").arg(t);
    }
    filtri << QStringLiteral("order=data.desc,numero.desc") << QStringLiteral("limit=1000");
    m_tabella->carica(m_client, QStringLiteral("v_fatture_storiche?") + filtri.join(QLatin1Char('&')));
}

void DialogoArchivioFatture::scegliCartella()
{
    QMessageBox domanda(this);
    domanda.setWindowTitle(windowTitle());
    domanda.setText(QStringLiteral("Da dove arrivano le fatture da caricare?"));
    domanda.setInformativeText(QStringLiteral(
        "Si sceglie una cartella: vengono letti tutti i file .xml e .p7m, anche nelle sottocartelle. "
        "Lo zip scaricato da Aruba va prima estratto (tasto destro, \"Estrai tutto\"). "
        "Le ricevute dello SDI e gli altri file vengono saltati, le fatture già presenti non si duplicano."));
    auto* aruba = domanda.addButton(QStringLiteral("Aruba"), QMessageBox::AcceptRole);
    auto* systemapp = domanda.addButton(QStringLiteral("SystemApp"), QMessageBox::AcceptRole);
    auto* altro = domanda.addButton(QStringLiteral("Altro"), QMessageBox::AcceptRole);
    domanda.addButton(QMessageBox::Cancel);
    domanda.exec();
    QString fonte;
    if (domanda.clickedButton() == aruba)
        fonte = QStringLiteral("aruba");
    else if (domanda.clickedButton() == systemapp)
        fonte = QStringLiteral("systemapp");
    else if (domanda.clickedButton() == altro)
        fonte = QStringLiteral("altro");
    else
        return;
    const QString cartella = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Cartella con le fatture"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    if (cartella.isEmpty())
        return;
    QPointer<DialogoArchivioFatture> io(this);
    importaCartella(cartella, fonte, [io](const QString& riepilogo) {
        if (!io)
            return;
        QMessageBox::information(io, io->windowTitle(), riepilogo);
    });
}

void DialogoArchivioFatture::importaCartella(const QString& cartella, const QString& fonte,
                                             std::function<void(const QString&)> fatto)
{
    auto stato = std::make_shared<Caricamento>();
    stato->file = fileFatture(cartella);
    stato->fonte = fonte;
    if (stato->file.isEmpty()) {
        fatto(QStringLiteral("Nella cartella non ci sono file .xml o .p7m."));
        return;
    }
    setEnabled(false);
    QPointer<DialogoArchivioFatture> io(this);
    auto passo = std::make_shared<std::function<void()>>();
    *passo = [io, stato, passo, fatto] {
        if (!io)
            return;
        // File che non sono fatture (ricevute, metadati): saltati senza chiedere al server
        while (stato->prossimo < stato->file.size()) {
            const QString percorso = stato->file.at(stato->prossimo);
            io->m_avanzamento->setText(QStringLiteral("Caricamento %1 di %2: %3")
                                           .arg(stato->prossimo + 1).arg(stato->file.size())
                                           .arg(QFileInfo(percorso).fileName()));
            QFile f(percorso);
            QString xml;
            if (f.open(QIODevice::ReadOnly))
                xml = xmlFatturaDaFile(percorso, f.readAll());
            ++stato->prossimo;
            if (xml.isEmpty()) {
                ++stato->scartate;
                continue;
            }
            io->m_client.rpc(QStringLiteral("importa_fattura_storica"),
                             {{"p_xml", xml}, {"p_nome_file", QFileInfo(percorso).fileName()}, {"p_fonte", stato->fonte}},
                             [io, stato, passo, percorso](const RispostaServer& r) {
                if (!io)
                    return;
                if (!r.ok()) {
                    ++stato->errori;
                    if (stato->dettagli.size() < 10)
                        stato->dettagli << QStringLiteral("%1: %2").arg(QFileInfo(percorso).fileName(), r.errore);
                    if (r.codice == QLatin1String("42501")) {   // senza permesso: inutile continuare
                        stato->prossimo = stato->file.size();
                    }
                } else {
                    const QString esito = r.json().object().value("esito").toString();
                    if (esito == QLatin1String("importata"))
                        ++stato->importate;
                    else if (esito == QLatin1String("gia_presente"))
                        ++stato->presenti;
                    else
                        ++stato->scartate;
                }
                (*passo)();
            });
            return;
        }
        io->setEnabled(true);
        io->m_avanzamento->clear();
        // La funzione tiene in vita se stessa: si libera dopo questo giro
        QTimer::singleShot(0, io, [passo] { *passo = {}; });
        QString testo = QStringLiteral("Fatture caricate: %1\nGià presenti nell'archivio: %2\nFile saltati (non fatture): %3")
                            .arg(stato->importate).arg(stato->presenti).arg(stato->scartate);
        if (stato->errori > 0)
            testo += QStringLiteral("\nErrori: %1\n\n%2").arg(stato->errori).arg(stato->dettagli.join(QLatin1Char('\n')));
        io->aggiorna();
        fatto(testo);
    };
    (*passo)();
}

bool mostraFattura(QWidget* parent, const QString& titolo, const QString& xml, const QString& azione)
{
    const QString html = fatturaHtml(xml);
    QDialog d(parent);
    d.setWindowTitle(titolo);
    d.resize(900, 700);
    auto* l = new QVBoxLayout(&d);
    auto* vista = new QTextBrowser(&d);
    vista->setObjectName("fattura_storica");
    vista->setHtml(html);
    l->addWidget(vista);
    auto* bottoni = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    auto* stampa = bottoni->addButton(QStringLiteral("Stampa…"), QDialogButtonBox::ActionRole);
    l->addWidget(bottoni);
    QObject::connect(bottoni, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    QObject::connect(stampa, &QPushButton::clicked, &d, [&d, html, titolo] {
        QPrinter stampante(QPrinter::HighResolution);
        QPrintPreviewDialog anteprima(&stampante, &d);
        anteprima.setWindowTitle(titolo);
        anteprima.resize(900, 700);
        QObject::connect(&anteprima, &QPrintPreviewDialog::paintRequested, &anteprima, [html](QPrinter* p) {
            QTextDocument documento;
            documento.setHtml(html);
            documento.print(p);
        });
        anteprima.exec();
    });
    if (!azione.isEmpty()) {
        auto* fai = bottoni->addButton(azione, QDialogButtonBox::AcceptRole);
        fai->setObjectName("azione_fattura");
        QObject::connect(fai, &QPushButton::clicked, &d, &QDialog::accept);
    }
    return d.exec() == QDialog::Accepted;
}

void DialogoArchivioFatture::mostra()
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    const QString titolo = QStringLiteral("%1 n. %2 del %3")
                               .arg(tipoBreve(f->value("tipo_documento").toString()), f->value("numero").toString(),
                                    QDate::fromString(f->value("data").toString(), Qt::ISODate).toString(QStringLiteral("dd/MM/yyyy")));
    QPointer<DialogoArchivioFatture> io(this);
    m_client.rpc(QStringLiteral("fattura_storica_xml"), {{"p_id", f->value("id").toString()}}, [io, titolo](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, io->windowTitle(), r);
            return;
        }
        mostraFattura(io, titolo, QJsonDocument::fromJson("[" + r.corpo + "]").array().first().toString());
    });
}

void DialogoArchivioFatture::salvaXml()
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    QString nome = f->value("nome_file").toString();
    if (nome.isEmpty() || nome.endsWith(QLatin1String(".p7m"), Qt::CaseInsensitive))
        nome = QStringLiteral("fattura-%1-%2.xml").arg(f->value("data").toString(), f->value("numero").toString());
    nome.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("-"));
    QPointer<DialogoArchivioFatture> io(this);
    m_client.rpc(QStringLiteral("fattura_storica_xml"), {{"p_id", f->value("id").toString()}}, [io, nome](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, io->windowTitle(), r);
            return;
        }
        const QString xml = QJsonDocument::fromJson("[" + r.corpo + "]").array().first().toString();
        const QString file = QFileDialog::getSaveFileName(io, QStringLiteral("Salva XML"), nome, QStringLiteral("XML (*.xml)"));
        if (file.isEmpty())
            return;
        QFile out(file);
        if (!out.open(QIODevice::WriteOnly) || out.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + xml.toUtf8()) < 0)
            QMessageBox::warning(io, io->windowTitle(), QStringLiteral("File non salvato: %1").arg(out.errorString()));
    });
}

} // namespace mdr
