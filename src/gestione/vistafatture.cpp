#include "vistafatture.h"

#include "comune.h"
#include "core/quantita.h"
#include "dialogoarchiviofatture.h"
#include "dialogoaruba.h"
#include "dialogoopenapi.h"
#include "openapi.h"
#include "tabellaserver.h"
#include "vistaclienti.h"
#include "stile.h"

#include <QSignalBlocker>
#include <QButtonGroup>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace mdr {

namespace {

QString nomeStato(const QString& s)
{
    static const QMap<QString, QString> nomi = {
        {"da_inviare", "Da inviare"}, {"invio_in_corso", "Invio in corso"}, {"inviata", "Inviata"},
        {"consegnata", "Consegnata"}, {"scartata", "SCARTATA"}, {"errore", "ERRORE"}};
    return nomi.value(s, s);
}

bool daCorreggere(const QJsonObject& f)
{
    const auto s = f.value("stato").toString();
    return s == QLatin1String("errore") || s == QLatin1String("scartata");
}

// Emissione di una fattura (da scontrino o con righe) o di una nota di credito.
class DialogoFattura : public QDialog {
public:
    // origine: per la nota di credito, la fattura che si storna.
    DialogoFattura(ClientServer& client, const QJsonObject& origine, QWidget* parent)
        : QDialog(parent)
        , m_client(client)
        , m_origine(origine)
        , m_id(QUuid::createUuid().toString(QUuid::WithoutBraces))   // stesso id se si riprova
    {
        const bool nota = !origine.isEmpty();
        setWindowTitle(nota ? QStringLiteral("Nota di credito sulla fattura %1").arg(origine.value("numero_documento").toString())
                            : QStringLiteral("Nuova fattura"));
        resize(860, 620);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        m_cliente = new QComboBox(this);
        riempiCombo(client, m_cliente,
                    QStringLiteral("clienti?select=id,ragione_sociale,cognome,nome&attivo=is.true&order=ragione_sociale.nullsfirst,cognome"),
                    &VistaClienti::nomeCliente, QStringLiteral("id"), origine.value("cliente_id").toVariant());
        m_cliente->setEnabled(!nota);
        m_pagamento = new QComboBox(this);
        m_pagamento->addItem(nota ? QStringLiteral("—") : QStringLiteral("Dal pagamento dello scontrino"), QVariant());
        for (const auto& [codice, nome] : QList<QPair<QString, QString>>{
                 {"MP01", "Contanti"}, {"MP02", "Assegno"}, {"MP05", "Bonifico"}, {"MP08", "Carta di pagamento"}})
            m_pagamento->addItem(QStringLiteral("%1 — %2").arg(codice, nome), codice);
        m_causale = new QLineEdit(this);
        form->addRow(QStringLiteral("Cliente"), m_cliente);
        form->addRow(QStringLiteral("Pagamento"), m_pagamento);
        form->addRow(QStringLiteral("Causale"), m_causale);
        layout->addLayout(form);

        auto* scelta = new QHBoxLayout;
        m_daScontrino = new QRadioButton(QStringLiteral("Fattura di uno scontrino"), this);
        auto* conRighe = new QRadioButton(QStringLiteral("Righe a mano"), this);
        scelta->addWidget(m_daScontrino);
        scelta->addWidget(conRighe);
        scelta->addStretch();
        layout->addLayout(scelta);

        m_pagine = new QStackedWidget(this);
        m_vendite = new TabellaServer({
            {"data_ora", QStringLiteral("Data"), ColonnaServer::DataOra},
            {"terminale_id", QStringLiteral("Cassa")},
            {"documento", QStringLiteral("Scontrino"), ColonnaServer::Testo,
             [](const QJsonObject& v) {
                 return QStringLiteral("%1-%2").arg(v.value("rt_azzeramento").toInt(), 4, 10, QChar('0'))
                     .arg(v.value("rt_numero").toInt(), 4, 10, QChar('0'));
             }},
            {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
        }, m_pagine);
        m_vendite->testoVuoto = QStringLiteral("Nessuna vendita recente");
        m_vendite->tabella()->horizontalHeader()->setStretchLastSection(true);   // tutta la larghezza
        m_pagine->addWidget(m_vendite);

        auto* paginaRighe = new QWidget(m_pagine);
        auto* lr = new QVBoxLayout(paginaRighe);
        lr->setContentsMargins(0, 0, 0, 0);
        m_righe = new QTableWidget(0, 4, paginaRighe);
        m_righe->setHorizontalHeaderLabels({QStringLiteral("Descrizione"), QStringLiteral("Quantità"),
                                            QStringLiteral("Prezzo IVA inclusa €"), QStringLiteral("IVA")});
        m_righe->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_righe->verticalHeader()->setVisible(false);
        lr->addWidget(m_righe, 1);
        auto* br = new QHBoxLayout;
        auto* piu = new QPushButton(QStringLiteral("Aggiungi riga"), paginaRighe);
        auto* meno = new QPushButton(QStringLiteral("Togli riga"), paginaRighe);
        br->addWidget(piu);
        br->addWidget(meno);
        br->addStretch();
        lr->addLayout(br);
        m_pagine->addWidget(paginaRighe);
        layout->addWidget(m_pagine, 1);

        auto* bottoni = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        m_ok = bottoni->button(QDialogButtonBox::Ok);
        m_ok->setText(nota ? QStringLiteral("Emetti nota di credito") : QStringLiteral("Emetti fattura"));
        layout->addWidget(bottoni);

        connect(m_daScontrino, &QRadioButton::toggled, this, [this](bool s) { m_pagine->setCurrentIndex(s ? 0 : 1); });
        connect(piu, &QPushButton::clicked, this, &DialogoFattura::aggiungiRiga);
        connect(meno, &QPushButton::clicked, this, [this] {
            if (m_righe->currentRow() >= 0)
                m_righe->removeRow(m_righe->currentRow());
        });
        connect(bottoni, &QDialogButtonBox::accepted, this, &DialogoFattura::emetti);
        connect(bottoni, &QDialogButtonBox::rejected, this, &QDialog::reject);

        // Aliquote per le righe a mano.
        QPointer<DialogoFattura> io(this);
        client.leggi(QStringLiteral("aliquote_iva?select=basis_points,natura,descrizione&attiva=is.true&order=basis_points.desc"),
                     [io](const RispostaServer& r) {
            if (!io)
                return;
            for (const auto& v : r.json().array())
                io->m_aliquote << v.toObject();
            if (io->m_righe->rowCount() == 0)
                io->aggiungiRiga();
        });

        if (nota) {
            // La nota di credito si emette con righe (docs/API.md).
            m_daScontrino->setEnabled(false);
            conRighe->setChecked(true);
            m_pagine->setCurrentIndex(1);
        } else {
            m_daScontrino->setChecked(true);
            // Senza quelli già fatturati (anche dalla cassa): il server li rifiuterebbe
            m_vendite->carica(client, QStringLiteral("vendite?select=id,data_ora,terminale_id,rt_azzeramento,rt_numero,totale,documenti()"
                                                     "&documenti.tipo=eq.fattura&documenti=is.null&tipo=eq.vendita&stato=eq.completata&order=data_ora.desc&limit=200"));
        }
    }

private:
    void aggiungiRiga()
    {
        const int r = m_righe->rowCount();
        m_righe->insertRow(r);
        m_righe->setItem(r, 0, new QTableWidgetItem);
        m_righe->setItem(r, 1, new QTableWidgetItem(QStringLiteral("1")));
        m_righe->setItem(r, 2, new QTableWidgetItem);
        auto* iva = new QComboBox(m_righe);
        for (const auto& a : std::as_const(m_aliquote))
            iva->addItem(a.value("descrizione").toString(), a);
        m_righe->setCellWidget(r, 3, iva);
        m_righe->setCurrentCell(r, 0);
    }

    void emetti()
    {
        if (!m_cliente->currentData().isValid()) {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Scegliere il cliente."));
            return;
        }
        QJsonObject p{{"id", m_id}, {"cliente_id", m_cliente->currentData().toString()}};
        if (!m_origine.isEmpty()) {
            p.insert("tipo", QStringLiteral("nota_credito"));
            p.insert("documento_origine_id", m_origine.value("id").toString());
        }
        if (m_pagamento->currentData().isValid())
            p.insert("modalita_pagamento", m_pagamento->currentData().toString());
        if (!m_causale->text().trimmed().isEmpty())
            p.insert("causale", m_causale->text().trimmed());

        if (m_daScontrino->isChecked()) {
            const auto v = m_vendite->selezionata();
            if (!v) {
                QMessageBox::warning(this, windowTitle(), QStringLiteral("Scegliere lo scontrino da fatturare."));
                return;
            }
            p.insert("vendita_id", v->value("id").toString());
        } else {
            QJsonArray righe;
            for (int r = 0; r < m_righe->rowCount(); ++r) {
                const QString descr = m_righe->item(r, 0)->text().trimmed();
                const auto q = Quantita::parse(m_righe->item(r, 1)->text());
                const auto prezzo = Money::parse(m_righe->item(r, 2)->text());
                if (descr.isEmpty() && m_righe->item(r, 2)->text().trimmed().isEmpty())
                    continue;   // riga vuota
                if (descr.isEmpty() || !q || *q <= Quantita() || !prezzo || *prezzo < Money()) {
                    QMessageBox::warning(this, windowTitle(), QStringLiteral("Riga %1: descrizione, quantità o prezzo non validi.").arg(r + 1));
                    return;
                }
                const auto iva = qobject_cast<QComboBox*>(m_righe->cellWidget(r, 3))->currentData().toJsonObject();
                QJsonObject riga{{"descrizione", descr}, {"quantita", qint64(q->millesimi())},
                                 {"prezzo_unitario", qint64(prezzo->cents())},
                                 {"aliquota_bp", iva.value("basis_points").toInt()}};
                if (!iva.value("natura").isNull())
                    riga.insert("natura", iva.value("natura"));
                righe.append(riga);
            }
            if (righe.isEmpty()) {
                QMessageBox::warning(this, windowTitle(), QStringLiteral("Aggiungere almeno una riga."));
                return;
            }
            p.insert("righe", righe);
        }

        m_ok->setEnabled(false);
        QPointer<DialogoFattura> io(this);
        m_client.rpc(QStringLiteral("emetti_fattura"), {{"p", p}}, [io](const RispostaServer& r) {
            if (!io)
                return;
            io->m_ok->setEnabled(true);
            if (!r.ok()) {
                mostraErroreServer(io, io->windowTitle(), r);
                return;
            }
            io->accept();
        });
    }

    ClientServer& m_client;
    QJsonObject m_origine;
    QString m_id;
    QComboBox* m_cliente;
    QComboBox* m_pagamento;
    QLineEdit* m_causale;
    QRadioButton* m_daScontrino;
    QStackedWidget* m_pagine;
    TabellaServer* m_vendite;
    QTableWidget* m_righe;
    QPushButton* m_ok;
    QList<QJsonObject> m_aliquote;
};

} // namespace

VistaFatture::VistaFatture(ClientServer& client, QWidget* parent)
    : VistaServer(client, parent)
{
    auto* layout = new QVBoxLayout(this);
    // Servizio per le fatture (Aruba, Openapi) e stato del connettore SDI
    auto* riquadro = new QHBoxLayout;
    m_statoSdi = new QLabel(this);
    m_statoSdi->setObjectName("stato_sdi");
    m_statoSdi->setWordWrap(true);
    m_statoSdi->setTextFormat(Qt::RichText);
    riquadro->addWidget(m_statoSdi, 1);
    m_openapi = new QPushButton(QStringLiteral("Collega le fatture…"), this);
    m_openapi->setObjectName("collega_openapi");
    m_aruba = new QPushButton(QStringLiteral("Aruba"), this);
    m_aruba->setObjectName("aruba");
    auto* menu = new QMenu(m_aruba);
    auto voce = [this, menu](const char* nome, const QString& testo, auto fa) {
        connect(menu->addAction(testo), &QAction::triggered, this, fa);
        menu->actions().constLast()->setObjectName(QLatin1String(nome));
    };
    voce("aruba_salva", QStringLiteral("1. Salva il file della fattura scelta…"), [this] { salvaPerAruba(); });
    voce("aruba_sito", QStringLiteral("2. Apri il sito di Aruba"), [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://fatturazioneelettronica.aruba.it")));
    });
    voce("aruba_caricata", QStringLiteral("3. Segna: caricata sul sito"), [this] { segnaAruba(QStringLiteral("caricata")); });
    menu->addSeparator();
    voce("aruba_consegnata", QStringLiteral("Segna: consegnata"), [this] { segnaAruba(QStringLiteral("consegnata")); });
    voce("aruba_scartata", QStringLiteral("Segna: scartata…"), [this] { segnaAruba(QStringLiteral("scartata")); });
    voce("aruba_da_caricare", QStringLiteral("Segna: ancora da caricare"), [this] { segnaAruba(QStringLiteral("da_caricare")); });
    menu->addSeparator();
    voce("aruba_fornitori", QStringLiteral("Scarica le fatture dei fornitori…"), [this] { caricaFornitori(); });
    m_aruba->setMenu(menu);
    m_aruba->hide();
    riquadro->addWidget(m_aruba);
    riquadro->addWidget(m_openapi);
    layout->addLayout(riquadro);
    connect(m_openapi, &QPushButton::clicked, this, &VistaFatture::collegaOpenapi);

    // Consumi Openapi: credito residuo, fatture del mese (con quelle comprese nel piano), richieste
    m_consumi = new QWidget(this);
    m_consumi->setObjectName("consumi_openapi");
    auto* consumi = new QVBoxLayout(m_consumi);
    consumi->setContentsMargins(0, 0, 0, 0);
    auto* tessere = new QHBoxLayout;
    tessere->setSpacing(10);
    auto tessera = [this, tessere](const QString& titolo, int peso) {
        auto* f = new QFrame(m_consumi);
        f->setObjectName("tessera_consumi");
        f->setStyleSheet(QStringLiteral("#tessera_consumi { background: rgba(127,127,127,0.10); border-radius: 8px; }"));
        auto* v = new QVBoxLayout(f);
        v->setContentsMargins(14, 10, 14, 10);
        v->setSpacing(2);
        auto* t = new QLabel(titolo, f);
        v->addWidget(t);
        auto* valore = new QLabel(QStringLiteral("—"), f);
        valore->setFont(fontGrande(valore->font(), 18, true));
        v->addWidget(valore);
        tessere->addWidget(f, peso);
        return std::pair{f, valore};
    };
    m_credito = tessera(QStringLiteral("Credito residuo"), 1).second;
    m_credito->setObjectName("credito_openapi");
    auto [fInvii, invii] = tessera(QStringLiteral("Fatture inviate questo mese"), 2);
    m_invii = invii;
    m_invii->setObjectName("invii_openapi");
    m_barraInvii = new QProgressBar(fInvii);
    m_barraInvii->setTextVisible(false);
    m_barraInvii->setFixedHeight(8);
    fInvii->layout()->addWidget(m_barraInvii);
    m_dettaglioInvii = new QLabel(fInvii);
    fInvii->layout()->addWidget(m_dettaglioInvii);
    m_richieste = tessera(QStringLiteral("Richieste a Openapi questo mese"), 1).second;
    m_richieste->setObjectName("richieste_openapi");
    consumi->addLayout(tessere);
    auto* sotto = new QHBoxLayout;
    m_notaConsumi = new QLabel(m_consumi);
    m_notaConsumi->setObjectName("nota_consumi");
    m_notaConsumi->setWordWrap(true);
    m_notaConsumi->setTextFormat(Qt::RichText);
    sotto->addWidget(m_notaConsumi, 1);
    m_aggiornaConsumi = new QPushButton(QStringLiteral("Aggiorna"), m_consumi);
    m_aggiornaConsumi->setObjectName("aggiorna_consumi");
    m_aggiornaConsumi->setToolTip(QStringLiteral("Chiede al server di rileggere credito e consumi da Openapi"));
    sotto->addWidget(m_aggiornaConsumi);
    consumi->addLayout(sotto);
    layout->addWidget(m_consumi);
    m_consumi->hide();
    connect(m_aggiornaConsumi, &QPushButton::clicked, this, [this] { caricaConsumi(QStringLiteral("richiedi_consumi_sdi")); });

    auto* barra = new QHBoxLayout;
    m_filtro = new QComboBox(this);
    m_filtro->addItem(QStringLiteral("Tutte"), QString());
    m_filtro->addItem(QStringLiteral("Da correggere (errore o scartate)"), QStringLiteral("stato=in.(errore,scartata)"));
    m_filtro->addItem(QStringLiteral("In attesa (da inviare, in invio, inviate)"),
                      QStringLiteral("stato=in.(da_inviare,invio_in_corso,inviata)"));
    barra->addWidget(m_filtro);
    barra->addStretch();
    auto* nuova = new QPushButton(QStringLiteral("Nuova fattura…"), this);
    nuova->setObjectName("nuova_fattura");
    m_nuova = nuova;
    m_nota = new QPushButton(QStringLiteral("Nota di credito…"), this);
    m_rigenera = new QPushButton(QStringLiteral("Rigenera e reinvia"), this);
    m_xml = new QPushButton(QStringLiteral("Vedi XML"), this);
    auto* bollo = new QPushButton(QStringLiteral("Bollo trimestrale…"), this);
    bollo->setObjectName("bollo");
    auto* storiche = new QPushButton(QStringLiteral("Archivio storico…"), this);
    storiche->setObjectName("archivio_storico");
    storiche->setToolTip(QStringLiteral("Fatture elettroniche di prima del gestionale (Aruba, SystemApp)"));
    connect(storiche, &QPushButton::clicked, this, [this] { apriArchivio(); });
    auto* aggiorna = new QPushButton(QStringLiteral("Aggiorna"), this);
    for (auto* b : {nuova, m_nota, m_rigenera, m_xml, aggiorna})
        barra->addWidget(b);
    // Nella riga sopra, accanto a Openapi: tutti in fila non stanno sullo schermo della cassa (1024)
    riquadro->insertWidget(1, bollo);
    riquadro->insertWidget(2, storiche);
    layout->addLayout(barra);

    m_tabella = new TabellaServer({
        {"data", QStringLiteral("Data"), ColonnaServer::Data},
        {"numero_documento", QStringLiteral("Numero")},
        {"tipo", QStringLiteral("Tipo"), ColonnaServer::Testo,
         [](const QJsonObject& f) { return f.value("tipo").toString() == QLatin1String("nota_credito") ? QStringLiteral("Nota di credito") : QStringLiteral("Fattura"); }},
        {"cliente", QStringLiteral("Cliente")},
        {"imponibile", QStringLiteral("Imponibile €"), ColonnaServer::Euro},
        {"imposta", QStringLiteral("IVA €"), ColonnaServer::Euro},
        {"totale", QStringLiteral("Totale €"), ColonnaServer::Euro},
        {"stato", QStringLiteral("Stato SDI"), ColonnaServer::Testo,
         [](const QJsonObject& f) { return nomeStato(f.value("stato").toString()); }},
        {"messaggio", QStringLiteral("Esito / errore"), ColonnaServer::Testo,
         [](const QJsonObject& f) {
             const auto e = f.value("ultimo_errore").toString();
             return e.isEmpty() ? f.value("sdi_messaggio").toString() : e;
         }},
    }, this);
    m_tabella->setObjectName("fatture");
    m_tabella->testoVuoto = QStringLiteral("Nessuna fattura");
    m_tabella->evidenzia = daCorreggere;
    layout->addWidget(m_tabella, 1);
    m_notaRosse = mdr::nota(QStringLiteral("In rosso: dati da correggere (Clienti o Negozio), poi «Rigenera e reinvia» entro 5 giorni."), this);
    layout->addWidget(m_notaRosse);

    connect(m_filtro, &QComboBox::currentIndexChanged, this, &VistaFatture::aggiorna);
    connect(nuova, &QPushButton::clicked, this, &VistaFatture::nuovaFattura);
    connect(m_nota, &QPushButton::clicked, this, &VistaFatture::notaDiCredito);
    connect(m_rigenera, &QPushButton::clicked, this, &VistaFatture::rigenera);
    connect(m_xml, &QPushButton::clicked, this, &VistaFatture::mostraXml);
    connect(aggiorna, &QPushButton::clicked, this, &VistaFatture::aggiorna);
    connect(bollo, &QPushButton::clicked, this, &VistaFatture::bolloTrimestrale);
    connect(m_tabella, &TabellaServer::selezioneCambiata, this, &VistaFatture::aggiornaPulsanti);
    connect(m_tabella, &TabellaServer::attivata, this, &VistaFatture::mostraXml);
    aggiornaPulsanti();
}

void VistaFatture::aggiornaPulsanti()
{
    const auto f = m_tabella->selezionata();
    m_nota->setEnabled(f && f->value("tipo").toString() == QLatin1String("fattura"));
    m_rigenera->setEnabled(f && daCorreggere(*f));
    m_xml->setEnabled(f.has_value());
    const QString stato = f ? f->value("stato").toString() : QString();
    // Quelle spedite dal programma hanno un esito che arriva da solo
    const bool aMano = f && f->value("sdi_stato").toString() == QLatin1String("A MANO");
    const QHash<QString, bool> voci{
        {QStringLiteral("aruba_salva"), stato == QLatin1String("da_inviare")},
        {QStringLiteral("aruba_caricata"), stato == QLatin1String("da_inviare")
                                               || (aMano && (stato == QLatin1String("consegnata") || stato == QLatin1String("scartata")))},
        {QStringLiteral("aruba_consegnata"), aMano && stato == QLatin1String("inviata")},
        {QStringLiteral("aruba_scartata"), aMano && stato == QLatin1String("inviata")},
        {QStringLiteral("aruba_da_caricare"), aMano && stato == QLatin1String("inviata")}};
    for (auto* a : m_aruba->menu()->actions()) {
        if (const auto v = voci.constFind(a->objectName()); v != voci.cend())
            a->setEnabled(*v);
    }
}

void VistaFatture::caricaStatoSdi()
{
    QPointer<VistaFatture> io(this);
    m_client.rpc(QStringLiteral("stato_sdi"), {}, [io](const RispostaServer& r) {
        if (!io || io->m_anno)
            return;
        if (!r.ok()) {
            // Server non aggiornato (manca stato_sdi) o operatore senza permesso: niente riquadro
            io->m_statoSdi->setText(QString());
            io->m_openapi->setVisible(r.stato != 404);
            io->m_aruba->hide();
            return;
        }
        const auto s = r.json().object();
        io->m_sdi = s;
        QString testo;
        const QString servizio = s.value("fornitore").toString();
        io->m_aruba->setVisible(servizio == QLatin1String("aruba_manuale"));
        io->m_openapi->setText(QStringLiteral("Collega le fatture…"));
        if (servizio == QLatin1String("aruba_manuale")) {
            testo = QStringLiteral("<b>Aruba, a mano</b> · scegliere una fattura e premere «Aruba»");
            io->m_openapi->setText(QStringLiteral("Cambia collegamento…"));
        } else if (servizio == QLatin1String("aruba")) {
            testo = QStringLiteral("<b>Aruba collegata</b> · %1 · utente %2")
                        .arg(s.value("ambiente").toString() == QLatin1String("produzione") ? QStringLiteral("fatture vere")
                                                                                            : QStringLiteral("PROVA"),
                             s.value("utente").toString().toHtmlEscaped());
            const auto ultimo = QDateTime::fromString(s.value("connettore").toObject().value("ultimo_ciclo").toString(), Qt::ISODate);
            if (ultimo.isValid())
                testo += QStringLiteral(" · ultimo contatto %1").arg(ultimo.toLocalTime().toString(QStringLiteral("dd/MM HH:mm")));
            io->m_openapi->setText(QStringLiteral("Cambia collegamento…"));
        } else if (s.value("collegato").toBool()) {
            testo = QStringLiteral("<b>Openapi collegato</b> · %1 · token %2")
                        .arg(s.value("ambiente").toString() == QLatin1String("produzione") ? QStringLiteral("PRODUZIONE")
                                                                                            : QStringLiteral("PROVA"),
                             s.value("token").toString().toHtmlEscaped());
            const auto scadenza = QDateTime::fromString(s.value("scadenza").toString(), Qt::ISODate);
            if (scadenza.isValid())
                testo += QStringLiteral(" · scade il %1").arg(scadenza.toLocalTime().toString(QStringLiteral("dd/MM/yyyy")));
            const auto k = s.value("connettore").toObject();
            const auto ultimo = QDateTime::fromString(k.value("ultimo_ciclo").toString(), Qt::ISODate);
            if (ultimo.isValid())
                testo += QStringLiteral(" · ultimo contatto %1").arg(ultimo.toLocalTime().toString(QStringLiteral("dd/MM HH:mm")));
            io->m_openapi->setText(QStringLiteral("Cambia collegamento…"));
        } else {
            testo = QStringLiteral("<b>Fatture elettroniche</b>");
        }
        const auto avvisi = s.value("avvisi").toArray();
        for (const auto& a : avvisi)
            testo += QStringLiteral("<br><span style=\"color:%2\">⚠ %1</span>").arg(a.toString().toHtmlEscaped(), coloriAttuali().pericolo.name());
        if (avvisi.isEmpty() && s.value("collegato").toBool())
            testo += QStringLiteral(" <span style=\"color:%1\">✓</span>").arg(coloriAttuali().successo.name());
        io->m_statoSdi->setText(testo);
    });
}

void VistaFatture::caricaConsumi(const QString& funzione)
{
    QPointer<VistaFatture> io(this);
    m_client.rpc(funzione, {}, [io, funzione](const RispostaServer& r) {
        if (!io)
            return;
        const auto c = r.ok() ? r.json().object() : QJsonObject();
        // Server non aggiornato, operatore senza permesso o Openapi non collegato: niente riquadro
        io->m_consumi->setVisible(c.value("collegato").toBool());
        if (!c.value("collegato").toBool())
            return;
        auto euroDa = [](qint64 centesimi) {
            return QStringLiteral("€ %1").arg(QString::number(centesimi / 100.0, 'f', 2).replace(QLatin1Char('.'), QLatin1Char(',')));
        };
        const bool chiave = c.value("chiave_salvata").toBool();
        const auto letti = c.value("consumi").toObject();
        const auto q = riepilogoConsumi(letti);
        io->m_credito->setText(q.creditoCentesimi >= 0 ? euroDa(q.creditoCentesimi) : QStringLiteral("—"));
        if (letti.isEmpty()) {
            io->m_invii->setText(QStringLiteral("—"));
            io->m_barraInvii->hide();
            io->m_dettaglioInvii->setText(QString());
            io->m_richieste->setText(QStringLiteral("—"));
        } else if (q.inviiCompresi > 0) {
            const int restano = std::max(0, q.inviiCompresi - q.invii);
            io->m_invii->setText(QStringLiteral("Ne restano %1 su %2").arg(restano).arg(q.inviiCompresi));
            io->m_barraInvii->setRange(0, q.inviiCompresi);
            io->m_barraInvii->setValue(std::min(q.invii, q.inviiCompresi));
            io->m_barraInvii->show();
            io->m_dettaglioInvii->setText(QStringLiteral("%1 inviate · comprese nel piano o gratuite: %2").arg(q.invii).arg(q.inviiCompresi));
        } else {
            io->m_invii->setText(QString::number(q.invii));
            io->m_barraInvii->hide();
            io->m_dettaglioInvii->setText(QStringLiteral("Nessuna fattura compresa nel piano: si pagano dal credito"));
        }
        if (!letti.isEmpty())
            io->m_richieste->setText(q.pagate > 0 ? QStringLiteral("%1 (%2 a pagamento)").arg(q.richieste).arg(q.pagate)
                                                  : QString::number(q.richieste));

        QStringList note;
        if (!chiave) {
            note << QStringLiteral("Per vedere credito e consumi, ricollegare l'account con email e APIKey (Cambia collegamento…).");
        } else {
            const auto quando = QDateTime::fromString(c.value("consumi_at").toString(), Qt::ISODate);
            if (quando.isValid())
                note << QStringLiteral("Aggiornato alle %1").arg(quando.toLocalTime().toString(QStringLiteral("HH:mm")));
            if (funzione == QLatin1String("richiedi_consumi_sdi") || !quando.isValid())
                note << QStringLiteral("il server li rilegge entro un paio di minuti");
            if (const auto errore = c.value("errore").toString(); !errore.isEmpty())
                note << QStringLiteral("<span style=\"color:%2\">⚠ %1</span>").arg(errore.toHtmlEscaped(), coloriAttuali().pericolo.name());
            if (q.inviiCompresi > 0 && q.inviiCompresi - q.invii < 5)
                note << QStringLiteral("<span style=\"color:%1\">⚠ Restano meno di 5 fatture comprese: poi si pagano dal credito</span>").arg(coloriAttuali().avviso.name());
        }
        io->m_aggiornaConsumi->setVisible(chiave);
        io->m_notaConsumi->setText(note.join(QStringLiteral(" · ")));
    });
}

void VistaFatture::collegaOpenapi()
{
    DialogoServizioFatture servizio(m_client, m_sdi, this);
    if (servizio.exec() == DialogoServizioFatture::ApriOpenapi) {
        // "Scollega" di quella finestra parla solo di Openapi
        const bool openapi = m_sdi.value("fornitore").toString(QStringLiteral("openapi")) == QLatin1String("openapi");
        DialogoOpenapi d(m_client, openapi ? m_sdi : QJsonObject(), this);
        d.exec();
    }
    aggiorna();
}

void VistaFatture::salvaPerAruba()
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    const QString titolo = QStringLiteral("Fattura per Aruba");
    const QString nome = nomeFileAruba(m_sdi.value("partita_iva").toString(), f->value("tipo").toString() == QLatin1String("nota_credito"),
                                       f->value("anno").toInt(), f->value("numero").toInt());
    QPointer<VistaFatture> io(this);
    m_client.rpc(QStringLiteral("fattura_xml"), {{"p_documento_id", f->value("id").toString()}},
                 [io, titolo, nome](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, titolo, r);
            return;
        }
        const QByteArray xml = QJsonDocument::fromJson("[" + r.corpo + "]").array().first().toString().toUtf8();
        const auto file = QFileDialog::getSaveFileName(io, titolo, nome, QStringLiteral("Fattura elettronica (*.xml)"));
        if (!io || file.isEmpty())
            return;
        QSaveFile f(file);
        if (xml.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write(xml) != xml.size() || !f.commit()) {
            QMessageBox::warning(io, titolo, QStringLiteral("File non salvato: %1").arg(f.errorString()));
            return;
        }
        QMessageBox::information(io, titolo, QStringLiteral("File salvato.\n\nSul sito di Aruba usare «Carica fattura» (non «Importa», "
                                                            "che archivia soltanto), ricontrollare e inviare. Poi tornare qui e scegliere «Segna: caricata sul sito»."));
    });
}

void VistaFatture::segnaAruba(const QString& esito)
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    QString messaggio;
    if (esito == QLatin1String("scartata")) {
        bool si = false;
        messaggio = QInputDialog::getText(this, QStringLiteral("Fattura scartata"), QStringLiteral("Motivo scritto sul sito di Aruba:"),
                                          QLineEdit::Normal, {}, &si);
        if (!si)
            return;
    }
    QPointer<VistaFatture> io(this);
    m_client.rpc(QStringLiteral("segna_fattura_aruba"),
                 {{"p_documento_id", f->value("id").toString()}, {"p_esito", esito}, {"p_messaggio", messaggio}},
                 [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok())
            mostraErroreServer(io, QStringLiteral("Fattura"), r);
        io->aggiorna();
    });
}

void VistaFatture::caricaFornitori()
{
    DialogoFornitoriAruba d(m_client, {}, m_impostazioni, this);
    if (d.exec() == QDialog::Accepted && !d.daControllare.isEmpty())
        emit controllaFattura(d.daControllare);
}

void VistaFatture::impostaAnno(int anno)
{
    m_anno = anno;
    const bool lavoro = anno == 0;
    for (auto* w : QList<QWidget*>{m_nuova, m_nota, m_rigenera, m_openapi, m_notaRosse, m_filtro})
        w->setVisible(lavoro);
    if (!lavoro) {
        m_consumi->hide();
        m_aruba->hide();
        m_statoSdi->setText(QStringLiteral("<b>Fatture del %1</b><br>Quelle fatte prima di MDR sono in «Archivio storico…»").arg(anno));
        m_filtro->setCurrentIndex(0);
    }
    m_tabella->testoVuoto = lavoro ? QStringLiteral("Nessuna fattura")
                                   : QStringLiteral("Nessuna fattura fatta con MDR nel %1").arg(anno);
}

void VistaFatture::trova(const QString& id)
{
    const QSignalBlocker blocco(m_filtro);
    m_filtro->setCurrentIndex(0);
    m_tabella->scegliAllArrivo(QStringLiteral("id"), id);
}

void VistaFatture::apriArchivio(const QString& cerca, const QString& id)
{
    DialogoArchivioFatture d(m_client, this, id.isEmpty() ? m_anno : 0);
    if (!id.isEmpty())
        d.trova(cerca, id);
    d.exec();
}

void VistaFatture::aggiorna()
{
    if (!m_anno) {
        caricaStatoSdi();
        caricaConsumi();
    }
    QString risorsa = QStringLiteral("v_fatture?order=data.desc,numero.desc&limit=%1").arg(m_anno ? 1000 : 300);
    if (m_anno)
        risorsa += QStringLiteral("&data=gte.%1-01-01&data=lte.%1-12-31").arg(m_anno);
    const auto filtro = m_filtro->currentData().toString();
    if (!filtro.isEmpty())
        risorsa += QLatin1Char('&') + filtro;
    m_tabella->carica(m_client, risorsa, [this](const QJsonArray&) { aggiornaPulsanti(); });
}

void VistaFatture::bolloTrimestrale()
{
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Imposta di bollo per trimestre"));
    d.resize(720, 360);
    auto* l = new QVBoxLayout(&d);
    auto* barra = new QHBoxLayout;
    barra->addWidget(new QLabel(QStringLiteral("Anno"), &d));
    auto* anno = new QSpinBox(&d);
    anno->setRange(2020, 2100);
    anno->setValue(m_anno ? m_anno : QDate::currentDate().year());
    barra->addWidget(anno);
    barra->addStretch();
    l->addLayout(barra);
    auto* tabella = new TabellaServer({
        {"trimestre", QStringLiteral("Trimestre"), ColonnaServer::Testo,
         [](const QJsonObject& r) { return QStringLiteral("%1° trimestre").arg(r.value("trimestre").toInt()); }},
        {"codice_tributo", QStringLiteral("Codice tributo F24")},
        {"numero_documenti", QStringLiteral("Fatture"), ColonnaServer::Intero},
        {"importo", QStringLiteral("Da versare €"), ColonnaServer::Euro},
        {"non_consegnate", QStringLiteral("Non ancora consegnate"), ColonnaServer::Intero},
    }, &d);
    tabella->setObjectName("bolli");
    tabella->testoVuoto = QStringLiteral("Nessuna fattura con bollo nell'anno");
    tabella->evidenzia = [](const QJsonObject& r) { return r.value("non_consegnate").toInt() > 0; };
    l->addWidget(tabella, 1);
    l->addWidget(mdr::nota(QStringLiteral("In rosso: fatture con bollo non ancora consegnate dallo SDI, da controllare prima del versamento."), &d));
    auto* chiudi = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    l->addWidget(chiudi);
    connect(chiudi, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto carica = [this, tabella, anno] {
        tabella->carica(m_client, QStringLiteral("v_bolli_trimestrali?anno=eq.%1&order=trimestre").arg(anno->value()));
    };
    connect(anno, &QSpinBox::valueChanged, &d, carica);
    carica();
    d.exec();
}

void VistaFatture::nuovaFattura()
{
    DialogoFattura d(m_client, {}, this);
    if (d.exec() == QDialog::Accepted)
        aggiorna();
}

void VistaFatture::notaDiCredito()
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    DialogoFattura d(m_client, *f, this);
    if (d.exec() == QDialog::Accepted)
        aggiorna();
}

void VistaFatture::rigenera()
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    QPointer<VistaFatture> io(this);
    m_client.rpc(QStringLiteral("rigenera_fattura_sdi"), {{"p_documento_id", f->value("id").toString()}},
                 [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok())
            mostraErroreServer(io, QStringLiteral("Rigenera fattura"), r);
        else
            QMessageBox::information(io, QStringLiteral("Rigenera fattura"),
                                     QStringLiteral("Fattura rigenerata e rimessa in coda per lo SDI."));
        io->aggiorna();
    });
}

void VistaFatture::mostraXml()
{
    const auto f = m_tabella->selezionata();
    if (!f)
        return;
    const QString numero = f->value("numero_documento").toString();
    QPointer<VistaFatture> io(this);
    m_client.rpc(QStringLiteral("fattura_xml"), {{"p_documento_id", f->value("id").toString()}},
                 [io, numero](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, QStringLiteral("Fattura"), r);
            return;
        }
        // La RPC restituisce una stringa JSON con l'XML.
        const QString xml = QJsonDocument::fromJson("[" + r.corpo + "]").array().first().toString();
        QDialog d(io);
        d.setWindowTitle(QStringLiteral("XML della fattura %1").arg(numero));
        d.resize(900, 640);
        auto* l = new QVBoxLayout(&d);
        auto* testo = new QPlainTextEdit(xml, &d);
        testo->setReadOnly(true);
        testo->setLineWrapMode(QPlainTextEdit::NoWrap);
        l->addWidget(testo);
        auto* bottoni = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Close, &d);
        l->addWidget(bottoni);
        QObject::connect(bottoni, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        QObject::connect(bottoni, &QDialogButtonBox::accepted, &d, [&d, xml, numero] {
            QString nome = numero;
            nome.replace(QLatin1Char('/'), QLatin1Char('-'));
            const auto file = QFileDialog::getSaveFileName(&d, QStringLiteral("Salva XML"),
                                                           QStringLiteral("fattura-%1.xml").arg(nome),
                                                           QStringLiteral("XML (*.xml)"));
            if (file.isEmpty())
                return;
            QFile f(file);
            if (f.open(QIODevice::WriteOnly))
                f.write(xml.toUtf8());
        });
        d.exec();
    });
}

} // namespace mdr
