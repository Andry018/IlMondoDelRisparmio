#include "dialogoaruba.h"

#include "archiviofatture.h"
#include "comune.h"
#include "dialogoarchiviofatture.h"
#include "filetabella.h"
#include "tabellaserver.h"
#include "vistaserver.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

namespace mdr {

static const QString kScartate = QStringLiteral("fatture/fornitori_scartate");

QString nomeFileAruba(const QString& partitaIva, bool notaCredito, int anno, int numero)
{
    QString piva = partitaIva.simplified().remove(QLatin1Char(' ')).toUpper();
    if (!piva.isEmpty() && piva.at(0).isDigit())
        piva.prepend(QLatin1String("IT"));
    // 36^5 = 60 milioni: 30 anni, due tipi, un milione di documenti ciascuno
    const int progressivo = (anno % 30) * 2'000'000 + (notaCredito ? 1'000'000 : 0) + numero % 1'000'000;
    return QStringLiteral("%1_%2.xml").arg(piva, QString::number(progressivo, 36).toUpper().rightJustified(5, QLatin1Char('0')));
}

DialogoServizioFatture::DialogoServizioFatture(ClientServer& client, const QJsonObject& stato, QWidget* parent)
    : QDialog(parent)
    , m_client(client)
    , m_stato(stato)
{
    setWindowTitle(QStringLiteral("Collega le fatture elettroniche"));
    setMinimumWidth(620);
    auto* l = new QVBoxLayout(this);
    l->addWidget(new QLabel(QStringLiteral("<b>Con quale servizio partono le fatture?</b>"), this));

    m_automatico = new QRadioButton(QStringLiteral("Aruba, da solo"), this);
    m_automatico->setObjectName("aruba_automatico");
    l->addWidget(m_automatico);
    l->addWidget(nota(QStringLiteral("Le fatture partono e quelle dei fornitori arrivano da sole. Serve un account Aruba "
                                     "Premium, oppure uno base collegato a un Premium con una delega."), this));
    m_accesso = new QWidget(this);
    auto* f = new QFormLayout(m_accesso);
    f->setContentsMargins(24, 0, 0, 0);
    m_utente = new QLineEdit(stato.value("utente").toString(), m_accesso);
    m_utente->setObjectName("utente_aruba");
    m_password = new QLineEdit(m_accesso);
    m_password->setObjectName("password_aruba");
    m_password->setEchoMode(QLineEdit::Password);
    if (stato.value("fornitore").toString() == QLatin1String("aruba"))
        m_password->setPlaceholderText(QStringLiteral("già salvata: scriverla solo se è cambiata"));
    m_ambiente = new QComboBox(m_accesso);
    m_ambiente->setObjectName("ambiente_aruba");
    m_ambiente->addItem(QStringLiteral("Fatture vere"), QStringLiteral("produzione"));
    m_ambiente->addItem(QStringLiteral("Prova (serve l'accesso di prova dato da Aruba)"), QStringLiteral("prova"));
    if (stato.value("fornitore").toString() == QLatin1String("aruba"))
        m_ambiente->setCurrentIndex(m_ambiente->findData(stato.value("ambiente").toString()));
    f->addRow(QStringLiteral("Nome utente Aruba"), m_utente);
    f->addRow(QStringLiteral("Password"), m_password);
    f->addRow(QStringLiteral("Tipo"), m_ambiente);
    f->addRow(nota(QStringLiteral("La password resta sul server del negozio (e nelle sue copie di sicurezza) e non si può "
                                  "più rileggere da qui."), m_accesso));
    l->addWidget(m_accesso);

    m_aMano = new QRadioButton(QStringLiteral("Aruba, a mano"), this);
    m_aMano->setObjectName("aruba_a_mano");
    l->addWidget(m_aMano);
    l->addWidget(nota(QStringLiteral("Per l'account base: il programma prepara il file, voi lo caricate sul sito di Aruba e "
                                     "poi lo segnate come caricato. Non serve scrivere nessuna password."), this));

    m_openapi = new QRadioButton(QStringLiteral("Openapi"), this);
    m_openapi->setObjectName("servizio_openapi");
    l->addWidget(m_openapi);
    l->addWidget(nota(QStringLiteral("Un altro servizio, a consumo. Per ricevere le fatture dei fornitori bisogna cambiare "
                                     "il codice destinatario."), this));

    auto* pulsanti = new QDialogButtonBox(this);
    m_ok = pulsanti->addButton(QStringLiteral("Salva"), QDialogButtonBox::AcceptRole);
    m_ok->setObjectName("salva_servizio");
    m_scollega = pulsanti->addButton(QStringLiteral("Scollega"), QDialogButtonBox::DestructiveRole);
    m_scollega->setVisible(stato.value("collegato").toBool());
    pulsanti->addButton(QStringLiteral("Chiudi"), QDialogButtonBox::RejectRole);
    l->addWidget(pulsanti);
    connect(m_ok, &QPushButton::clicked, this, &DialogoServizioFatture::salva);
    connect(m_scollega, &QPushButton::clicked, this, &DialogoServizioFatture::scollega);
    connect(pulsanti, &QDialogButtonBox::rejected, this, &QDialog::reject);
    for (auto* r : {m_automatico, m_aMano, m_openapi})
        connect(r, &QRadioButton::toggled, this, &DialogoServizioFatture::scelta);

    const QString ora = stato.value("collegato").toBool() ? stato.value("fornitore").toString(QStringLiteral("openapi")) : QString();
    (ora == QLatin1String("aruba") ? m_automatico : ora == QLatin1String("openapi") ? m_openapi : m_aMano)->setChecked(true);
    scelta();
}

void DialogoServizioFatture::scelta()
{
    m_accesso->setEnabled(m_automatico->isChecked());
    m_ok->setText(m_openapi->isChecked() ? QStringLiteral("Avanti…") : QStringLiteral("Salva"));
}

void DialogoServizioFatture::salva()
{
    if (m_openapi->isChecked()) {
        done(ApriOpenapi);
        return;
    }
    if (m_stato.value("partita_iva").toString().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Inserire prima la partita IVA nella scheda Negozio."));
        return;
    }
    if (m_aMano->isChecked()) {
        chiama(QStringLiteral("salva_configurazione_sdi"), {{"p", QJsonObject{{"fornitore", "aruba_manuale"}}}},
               QStringLiteral("Fatto. Nella scheda Fatture c'è ora il tasto «Aruba»: da lì si salva il file da caricare "
                              "sul sito e si segna com'è andata."));
        return;
    }
    const QString utente = m_utente->text().trimmed();
    const bool stesso = m_stato.value("fornitore").toString() == QLatin1String("aruba")
                        && utente == m_stato.value("utente").toString()
                        && m_ambiente->currentData().toString() == m_stato.value("ambiente").toString();
    if (utente.isEmpty() || (m_password->text().isEmpty() && !stesso)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Scrivere nome utente e password di Aruba."));
        return;
    }
    const int attesa = m_stato.value("in_attesa").toInt();
    if (!stesso && m_ambiente->currentData().toString() == QLatin1String("produzione")) {
        QString testo = QStringLiteral("Le fatture partiranno davvero, da sole. Una fattura inviata non si ritira: si corregge "
                                       "solo con una nota di credito.");
        if (attesa > 0)
            testo += QStringLiteral("\n\nCe ne sono %1 da inviare, che partiranno subito. Se qualcuna è già stata caricata a "
                                    "mano sul sito di Aruba, segnarla prima come caricata: altrimenti parte due volte.").arg(attesa);
        if (QMessageBox::question(this, windowTitle(), testo + QStringLiteral("\n\nContinuare?")) != QMessageBox::Yes)
            return;
    }
    const QJsonObject p{{"fornitore", "aruba"}, {"utente", utente}, {"password", m_password->text()},
                        {"ambiente", m_ambiente->currentData().toString()}};
    m_password->clear();
    chiama(QStringLiteral("salva_configurazione_sdi"), {{"p", p}},
           QStringLiteral("Salvato. Entro un paio di minuti il server prova a entrare in Aruba: premere «Aggiorna» nella "
                          "scheda Fatture per vedere se è andato tutto bene."));
}

void DialogoServizioFatture::scollega()
{
    if (QMessageBox::question(this, windowTitle(),
            QStringLiteral("Scollegare? Le fatture resteranno in attesa finché non si ricollega.")) == QMessageBox::Yes)
        chiama(QStringLiteral("rimuovi_configurazione_sdi"), {}, {});
}

void DialogoServizioFatture::chiama(const QString& funzione, const QJsonObject& parametri, const QString& fatto)
{
    m_ok->setEnabled(false);
    m_scollega->setEnabled(false);
    QPointer<DialogoServizioFatture> io(this);
    m_client.rpc(funzione, parametri, [io, fatto](const RispostaServer& r) {
        if (!io)
            return;
        io->m_ok->setEnabled(true);
        io->m_scollega->setEnabled(true);
        if (!r.ok()) {
            if (r.codice == QLatin1String("42501"))
                QMessageBox::warning(io, io->windowTitle(), QStringLiteral("Solo un amministratore può collegare le fatture."));
            else
                mostraErroreServer(io, io->windowTitle(), r);
            return;
        }
        if (!fatto.isEmpty())
            QMessageBox::information(io, io->windowTitle(), fatto);
        if (io)
            io->accept();
    });
}

QList<FileFattura> fattureNelFile(const QString& percorso)
{
    QFile f(percorso);
    // Nella cartella Download c'è di tutto: uno zip di fatture è molto più piccolo
    if (f.size() > 50'000'000 || !f.open(QIODevice::ReadOnly))
        return {};
    const QString nome = QFileInfo(percorso).fileName();
    const QByteArray dati = f.readAll();
    QList<FileFattura> r;
    if (nome.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) {
        const auto dentro = fileNelloZip(dati, {QStringLiteral(".xml"), QStringLiteral(".p7m")});
        for (const auto& [n, contenuto] : dentro) {
            if (const QString xml = xmlFatturaDaFile(n, contenuto); !xml.isEmpty())
                r.append({n.section(QLatin1Char('/'), -1), xml});
        }
    } else if (const QString xml = xmlFatturaDaFile(nome, dati); !xml.isEmpty()) {
        r.append({nome, xml});
    }
    return r;
}

namespace {

QString descrizione(const QJsonObject& f)
{
    return QStringLiteral("%1, n. %2 del %3")
        .arg(f.value("fornitore").toString(), f.value("numero").toString(),
             QDate::fromString(f.value("data").toString(), Qt::ISODate).toString(QStringLiteral("dd/MM/yyyy")));
}

} // namespace

void controllaFattureFornitori(ClientServer& client, const QStringList& file, QWidget* parent,
                               std::function<void(const FattureTrovate&)> fatto)
{
    struct Stato {
        QList<FileFattura> fatture;
        int prossima = 0;
        FattureTrovate esito;
    };
    auto stato = std::make_shared<Stato>();
    for (const auto& percorso : file) {
        const auto trovate = fattureNelFile(percorso);
        if (trovate.isEmpty())
            ++stato->esito.saltate;
        stato->fatture << trovate;
    }
    QPointer<QWidget> io(parent);
    auto passo = std::make_shared<std::function<void()>>();
    *passo = [&client, io, stato, passo, fatto = std::move(fatto)] {
        if (!io)
            return;
        if (stato->prossima >= stato->fatture.size()) {
            // La funzione tiene in vita se stessa: si libera dopo questo giro
            QTimer::singleShot(0, io, [passo, stato, fatto] {
                *passo = {};
                fatto(stato->esito);
            });
            return;
        }
        const FileFattura f = stato->fatture.at(stato->prossima++);
        client.rpc(QStringLiteral("importa_fattura_passiva"),
                   {{"p_xml", f.xml}, {"p_nome_file", f.nome}, {"p_solo_controllo", true}},
                   [stato, passo, f](const RispostaServer& r) {
            auto o = r.ok() ? r.json().object() : QJsonObject();
            const QString esito = o.value("esito").toString();
            auto& e = stato->esito;
            if (!r.ok()) {
                e.problemi << QStringLiteral("%1: %2").arg(f.nome, r.errore);
                if (r.codice == QLatin1String("42501") || r.stato == 0)   // senza permesso o senza server: inutile continuare
                    stato->prossima = int(stato->fatture.size());
            } else if (esito == QLatin1String("nuova")) {
                o.insert("xml", f.xml);
                o.insert("nome_file", f.nome);
                // La stessa fattura firmata o no, o scaricata due volte
                o.insert("impronta", QStringList{o.value("partita_iva").toString(), o.value("tipo_documento").toString(),
                                                 o.value("numero").toString(), o.value("data").toString()}.join(QLatin1Char('|')));
                e.nuove.append(o);
            } else if (esito == QLatin1String("gia_presente")) {
                ++e.presenti;
            } else {
                ++e.saltate;
            }
            (*passo)();
        });
    };
    (*passo)();
}

DialogoFornitoriAruba::DialogoFornitoriAruba(ClientServer& client, const QString& cartella, const QString& impostazioni,
                                             QWidget* parent)
    : QDialog(parent)
    , m_client(client)
    , m_cartella(cartella.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : cartella)
    , m_impostazioni(impostazioni)
{
    if (!m_impostazioni.isEmpty())
        m_scartate = QSettings(m_impostazioni, QSettings::IniFormat).value(kScartate).toStringList();
    setWindowTitle(QStringLiteral("Fatture dei fornitori da Aruba"));
    setMinimumSize(780, 540);
    auto* l = new QVBoxLayout(this);
    auto* testa = new QHBoxLayout;
    auto* passi = new QLabel(QStringLiteral(
        "<b>1.</b> Aprire il sito di Aruba, entrare e scaricare le fatture ricevute (anche in uno zip).<br>"
        "<b>2.</b> Tornare qui: compaiono nell'elenco da sole.<br>"
        "<b>3.</b> Guardarle una per una, poi importare quelle giuste."), this);
    passi->setWordWrap(true);
    testa->addWidget(passi, 1);
    auto* sito = new QPushButton(QStringLiteral("Apri il sito di Aruba"), this);
    sito->setObjectName("apri_sito_aruba");
    testa->addWidget(sito);
    l->addLayout(testa);
    m_stato = new QLabel(this);
    m_stato->setObjectName("stato_fornitori");
    m_stato->setWordWrap(true);
    l->addWidget(m_stato);
    m_elenco = new TabellaServer({
        {"fornitore", QStringLiteral("Fornitore")},
        {"numero", QStringLiteral("Numero")},
        {"data", QStringLiteral("Data"), ColonnaServer::Data},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
        {"nome_file", QStringLiteral("File")},
    }, this);
    m_elenco->setObjectName("elenco_fornitori");
    m_elenco->testoVuoto = QStringLiteral("In attesa delle fatture nella cartella Download…");
    l->addWidget(m_elenco, 1);
    auto* azioni = new QHBoxLayout;
    m_vedi = new QPushButton(QStringLiteral("Vedi la fattura"), this);
    m_vedi->setObjectName("vedi_fornitore");
    m_importa = new QPushButton(QStringLiteral("Importa"), this);
    m_importa->setObjectName("importa_fornitore");
    m_scarta = new QPushButton(QStringLiteral("Scarta"), this);
    m_scarta->setObjectName("scarta_fornitore");
    m_ancheScartate = new QCheckBox(QStringLiteral("Mostra anche le scartate"), this);
    m_ancheScartate->setObjectName("anche_scartate");
    azioni->addWidget(m_vedi);
    azioni->addWidget(m_importa);
    azioni->addWidget(m_scarta);
    azioni->addStretch(1);
    azioni->addWidget(m_ancheScartate);
    l->addLayout(azioni);
    l->addWidget(nota(QStringLiteral("Importare non cambia giacenze e prezzi: la fattura va in Magazzino, dove si controllano "
                                     "articoli, pezzi e prezzi prima di confermare il carico. Si guardano i file .xml, .p7m e "
                                     ".zip degli ultimi 7 giorni; i file restano dove sono."), this));
    auto* pulsanti = new QDialogButtonBox(this);
    auto* scegli = pulsanti->addButton(QStringLiteral("Scegli i file…"), QDialogButtonBox::ActionRole);
    pulsanti->addButton(QStringLiteral("Chiudi"), QDialogButtonBox::RejectRole);
    l->addWidget(pulsanti);
    for (auto* b : findChildren<QPushButton*>())
        b->setAutoDefault(false);   // Invio non deve importare per sbaglio
    connect(pulsanti, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(sito, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://fatturazioneelettronica.aruba.it")));
    });
    connect(scegli, &QPushButton::clicked, this, [this] {
        const auto file = QFileDialog::getOpenFileNames(this, windowTitle(), m_cartella,
                                                        QStringLiteral("Fatture elettroniche (*.xml *.p7m *.zip)"));
        if (!file.isEmpty() && !m_occupato)
            leggi(file);
    });
    connect(m_vedi, &QPushButton::clicked, this, &DialogoFornitoriAruba::vedi);
    connect(m_importa, &QPushButton::clicked, this, &DialogoFornitoriAruba::importa);
    connect(m_scarta, &QPushButton::clicked, this, &DialogoFornitoriAruba::scarta);
    connect(m_elenco, &TabellaServer::attivata, this, &DialogoFornitoriAruba::vedi);
    connect(m_elenco, &TabellaServer::selezioneCambiata, this, [this] {
        const auto f = m_elenco->selezionata();
        m_vedi->setEnabled(f.has_value());
        m_importa->setEnabled(f.has_value() && !m_occupato);
        m_scarta->setEnabled(f.has_value() && !m_occupato);
        m_scarta->setText(f && m_scartate.contains(f->value("impronta").toString()) ? QStringLiteral("Rimetti tra le nuove")
                                                                                     : QStringLiteral("Scarta"));
    });
    connect(m_ancheScartate, &QCheckBox::toggled, this, [this] { mostraElenco(); });
    mostraElenco();
    auto* orologio = new QTimer(this);
    connect(orologio, &QTimer::timeout, this, &DialogoFornitoriAruba::controlla);
    orologio->start(2000);
    controlla();
}

void DialogoFornitoriAruba::controlla()
{
    // Con l'anteprima o una domanda aperta l'elenco non cambia sotto gli occhi
    if (m_occupato || (QApplication::activeModalWidget() && QApplication::activeModalWidget() != this))
        return;
    const auto limite = QDateTime::currentDateTime().addDays(-7);
    QSet<QString> visti;
    QStringList pronti;
    const auto file = QDir(m_cartella).entryInfoList({QStringLiteral("*.xml"), QStringLiteral("*.p7m"), QStringLiteral("*.zip")},
                                                     QDir::Files, QDir::Time | QDir::Reversed);
    for (const auto& f : file) {
        // Un file copiato tiene la data vecchia: conta anche quando è stato creato qui
        if (std::max(f.lastModified(), f.birthTime()) < limite)
            continue;
        const QString chiave = QStringLiteral("%1|%2|%3").arg(f.filePath()).arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
        visti.insert(chiave);
        if (m_visti.contains(chiave) && !m_fatti.contains(chiave) && f.size() > 0) {
            m_fatti.insert(chiave);
            pronti << f.filePath();
        }
    }
    m_visti = visti;
    if (!pronti.isEmpty())
        leggi(pronti);
}

void DialogoFornitoriAruba::leggi(const QStringList& file)
{
    m_occupato = true;
    m_stato->setText(QStringLiteral("Lettura dei file…"));
    controllaFattureFornitori(m_client, file, this, [this](const FattureTrovate& t) {
        m_occupato = false;
        for (const auto& v : t.nuove) {
            const QString impronta = v.toObject().value("impronta").toString();
            const bool doppia = std::any_of(m_nuove.cbegin(), m_nuove.cend(), [&](const QJsonValue& g) {
                return g.toObject().value("impronta").toString() == impronta;
            });
            if (!doppia)
                m_nuove.append(v);
        }
        QStringList testo;
        if (t.presenti > 0)
            testo << (t.presenti == 1 ? QStringLiteral("1 già registrata") : QStringLiteral("%1 già registrate").arg(t.presenti));
        if (!t.problemi.isEmpty())
            testo << QStringLiteral("<b>%1 non lette</b> (%2)").arg(t.problemi.size()).arg(t.problemi.constFirst().toHtmlEscaped());
        mostraElenco(testo.join(QStringLiteral(" · ")));
    });
}

void DialogoFornitoriAruba::mostraElenco(const QString& premessa)
{
    const auto scelta = m_elenco->selezionata();
    QJsonArray righe;
    int scartate = 0;
    for (const auto& v : std::as_const(m_nuove)) {
        const bool scartata = m_scartate.contains(v.toObject().value("impronta").toString());
        scartate += scartata;
        if (!scartata || m_ancheScartate->isChecked())
            righe.append(v);
    }
    if (scelta)
        m_elenco->scegliAllArrivo(QStringLiteral("impronta"), scelta->value("impronta").toString());
    m_elenco->mostra(righe);
    if (!m_elenco->selezionata() && !righe.isEmpty())
        m_elenco->tabella()->selectRow(0);
    emit m_elenco->selezioneCambiata();
    const int nuove = int(m_nuove.size()) - scartate;
    QString testo = nuove == 0   ? QStringLiteral("Nessuna fattura nuova da guardare")
                    : nuove == 1 ? QStringLiteral("<b>1 fattura nuova</b> da guardare")
                                 : QStringLiteral("<b>%1 fatture nuove</b> da guardare").arg(nuove);
    if (scartate > 0)
        testo += scartate == 1 ? QStringLiteral(" · 1 scartata") : QStringLiteral(" · %1 scartate").arg(scartate);
    if (!premessa.isEmpty())
        testo += QStringLiteral(" · ") + premessa;
    m_stato->setText(testo);
}

void DialogoFornitoriAruba::vedi()
{
    const auto f = m_elenco->selezionata();
    if (f && mostraFattura(this, descrizione(*f), f->value("xml").toString(), QStringLiteral("Importa")))
        importa();
}

void DialogoFornitoriAruba::togli(const QString& impronta)
{
    for (qsizetype i = m_nuove.size() - 1; i >= 0; --i)
        if (m_nuove.at(i).toObject().value("impronta").toString() == impronta)
            m_nuove.removeAt(i);
}

void DialogoFornitoriAruba::importa()
{
    const auto f = m_elenco->selezionata();
    if (!f || m_occupato)
        return;
    m_occupato = true;
    m_importa->setEnabled(false);
    m_scarta->setEnabled(false);
    const auto fattura = *f;
    QPointer<DialogoFornitoriAruba> io(this);
    m_client.rpc(QStringLiteral("importa_fattura_passiva"),
                 {{"p_xml", fattura.value("xml").toString()}, {"p_nome_file", fattura.value("nome_file").toString()}},
                 [io, fattura](const RispostaServer& r) {
        if (!io)
            return;
        io->m_occupato = false;
        const auto o = r.ok() ? r.json().object() : QJsonObject();
        const QString esito = o.value("esito").toString();
        if (esito != QLatin1String("importata") && esito != QLatin1String("gia_presente")) {
            io->mostraElenco();
            if (!r.ok())
                mostraErroreServer(io, io->windowTitle(), r);
            else
                QMessageBox::warning(io, io->windowTitle(), QStringLiteral("Non importata: %1.").arg(o.value("motivo").toString()));
            return;
        }
        io->togli(fattura.value("impronta").toString());
        io->mostraElenco();
        if (o.value("righe").toInt() < 0) {
            QMessageBox::warning(io, io->windowTitle(), QStringLiteral("Fattura importata, ma le sue righe non si leggono: il carico "
                                                                       "va scritto a mano in Magazzino."));
            return;
        }
        if (QMessageBox::question(io, io->windowTitle(),
                                  QStringLiteral("Importata: %1.\n\nControllare subito articoli, pezzi e prezzi?\n(Si può fare anche "
                                                 "dopo, in Magazzino.)").arg(descrizione(fattura))) == QMessageBox::Yes && io) {
            io->daControllare = o.value("id").toString();
            io->accept();
        }
    });
}

void DialogoFornitoriAruba::scarta()
{
    const auto f = m_elenco->selezionata();
    if (!f || m_occupato)
        return;
    const QString impronta = f->value("impronta").toString();
    if (!m_scartate.removeOne(impronta))
        m_scartate.append(impronta);
    while (m_scartate.size() > 500)
        m_scartate.removeFirst();
    if (!m_impostazioni.isEmpty())
        QSettings(m_impostazioni, QSettings::IniFormat).setValue(kScartate, m_scartate);
    mostraElenco();
}

} // namespace mdr
