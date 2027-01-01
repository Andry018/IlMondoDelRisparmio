#include "dialoginventari.h"

#include "comune.h"

#include "core/money.h"
#include "core/quantita.h"
#include "tabellaserver.h"
#include "vistaserver.h"
#include "stile.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStyle>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>

namespace mdr {

namespace {

QString dataOra(const QJsonValue& v)
{
    return QDateTime::fromString(v.toString(), Qt::ISODate).toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm"));
}

// Differenza al costo ultimo: millesimi × centesimi / 1000, arrotondata come il resto del programma.
qint64 valoreDifferenza(const QJsonObject& r)
{
    return dividiArrotondando(r.value("differenza").toInteger() * r.value("costo_ultimo").toInteger(), 1000);
}

QString testoInventario(const QJsonObject& i)
{
    static const QHash<QString, QString> stati{{"aperto", QStringLiteral("aperto")},
                                               {"chiuso", QStringLiteral("chiuso")},
                                               {"annullato", QStringLiteral("annullato")}};
    return QStringLiteral("%1 — %2 (%3)").arg(dataOra(i.value("aperto_at")).left(10), i.value("descrizione").toString(),
                                             stati.value(i.value("stato").toString(), i.value("stato").toString()));
}

// "12", "2,5" oppure "3x12" (scatole per pezzi), come sul palmare
std::optional<Quantita> quantitaScritta(const QString& testo)
{
    static const QRegularExpression per(QStringLiteral("[xX*\u00d7]"));
    const auto parti = testo.split(per);
    if (parti.size() == 1)
        return Quantita::parse(testo);
    if (parti.size() != 2)
        return std::nullopt;
    const auto a = Quantita::parse(parti.at(0)), b = Quantita::parse(parti.at(1));
    if (!a || !b)
        return std::nullopt;
    return Quantita::fromMillesimi(dividiArrotondando(a->millesimi() * b->millesimi(), 1000));
}

int cifre(const QString& testo)
{
    return int(std::count_if(testo.cbegin(), testo.cend(), [](QChar c) { return c.isDigit(); }));
}

void grande(QWidget* w, int punti, bool grassetto = false)
{
    w->setStyleSheet(QStringLiteral("font-size: %1pt;%2").arg(punti).arg(grassetto ? QStringLiteral(" font-weight: bold;") : QString()));
}

} // namespace

DialogoInventari::DialogoInventari(ClientServer& client, QWidget* parent)
    : QDialog(parent)
    , m_client(client)
{
    setWindowTitle(QStringLiteral("Inventari"));
    resize(1080, 760);
    auto* layout = new QVBoxLayout(this);

    // Inventario scelto e azioni
    auto* sopra = new QHBoxLayout;
    m_scelta = new QComboBox(this);
    m_scelta->setObjectName("inventario_scelto");
    m_scelta->setMinimumContentsLength(40);
    m_nuovo = new QPushButton(style()->standardIcon(QStyle::SP_FileIcon), QStringLiteral("Nuovo inventario…"), this);
    m_nuovo->setObjectName("nuovo_inventario");
    m_chiudi = new QPushButton(style()->standardIcon(QStyle::SP_DialogApplyButton), QStringLiteral("Chiudi e registra…"), this);
    m_chiudi->setObjectName("chiudi_inventario");
    m_annulla = new QPushButton(style()->standardIcon(QStyle::SP_DialogCancelButton), QStringLiteral("Annulla inventario"), this);
    m_annulla->setObjectName("annulla_inventario");
    sopra->addWidget(new QLabel(QStringLiteral("Inventario"), this));
    sopra->addWidget(m_scelta, 1);
    sopra->addWidget(m_nuovo);
    sopra->addWidget(m_chiudi);
    sopra->addWidget(m_annulla);
    layout->addLayout(sopra);

    m_stato = new QLabel(this);
    m_stato->setObjectName("stato_inventario");
    m_stato->setWordWrap(true);
    layout->addWidget(m_stato);

    // Conta dal computer con la pistola, sulla stessa conta dei palmari. Scritte grandi: chi gira con la
    // pistola senza fili guarda lo schermo da lontano.
    auto* prima = new QHBoxLayout;
    m_codice = new QLineEdit(this);
    m_codice->setObjectName("conta_codice");
    m_codice->setPlaceholderText(QStringLiteral("Leggi il codice con la pistola, oppure scrivilo e premi Invio"));
    grande(m_codice, 15);
    m_uno = new QCheckBox(QStringLiteral("Ogni lettura conta 1 pezzo"), this);
    m_uno->setObjectName("conta_uno");
    m_uno->setToolTip(QStringLiteral("Si passa la pistola su ogni pezzo, senza tornare al computer a scrivere la quantità"));
    grande(m_uno, 12);
    prima->addWidget(m_codice, 1);
    prima->addWidget(m_uno);
    layout->addLayout(prima);

    auto* conta = new QHBoxLayout;
    m_articolo = new QLabel(this);
    m_articolo->setObjectName("conta_articolo");
    m_articolo->setWordWrap(true);
    m_articolo->setMinimumHeight(56);
    grande(m_articolo, 16, true);
    m_quantita = new QLineEdit(this);
    m_quantita->setObjectName("conta_quantita");
    m_quantita->setPlaceholderText(QStringLiteral("Quanti?"));
    m_quantita->setAlignment(Qt::AlignCenter);
    m_quantita->setFixedWidth(170);
    m_quantita->setToolTip(QStringLiteral("Anche 3x12: tre scatole da dodici"));
    grande(m_quantita, 20, true);
    m_unita = new QLabel(this);
    grande(m_unita, 13);
    m_registra = new QPushButton(QStringLiteral("Conta"), this);
    m_registra->setObjectName("registra_conta");
    grande(m_registra, 14, true);
    m_inTutto = new QPushButton(QStringLiteral("In tutto sono questi"), this);
    m_inTutto->setObjectName("conta_in_tutto");
    grande(m_inTutto, 12);
    conta->addWidget(m_articolo, 1);
    conta->addWidget(m_quantita);
    conta->addWidget(m_unita);
    conta->addWidget(m_registra);
    conta->addWidget(m_inTutto);
    layout->addLayout(conta);
    m_gia = new QLabel(this);
    m_gia->setObjectName("conta_gia");
    layout->addWidget(m_gia);

    auto* dopo = new QHBoxLayout;
    m_esito = new QLabel(this);
    m_esito->setObjectName("esito_conta");
    m_esito->setWordWrap(true);
    m_togli = new QPushButton(QStringLiteral("Togli l'ultima conta"), this);
    m_togli->setObjectName("togli_conta");
    dopo->addWidget(m_esito, 1);
    dopo->addWidget(m_togli);
    layout->addLayout(dopo);

    m_riquadroSistemare = new QWidget(this);
    auto* sistemare = new QHBoxLayout(m_riquadroSistemare);
    sistemare->setContentsMargins(0, 0, 0, 0);
    m_sistemare = new QLabel(m_riquadroSistemare);
    m_sistemare->setObjectName("conta_da_sistemare");
    m_sistemare->setWordWrap(true);
    m_sistemare->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* sistemati = new QPushButton(QStringLiteral("Sistemati"), m_riquadroSistemare);
    sistemati->setObjectName("conta_sistemati");
    sistemati->setToolTip(QStringLiteral("Toglie questi codici dall'elenco"));
    sistemare->addWidget(m_sistemare, 1);
    sistemare->addWidget(sistemati);
    layout->addWidget(m_riquadroSistemare);
    connect(sistemati, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Codici da sistemare"),
                                  QStringLiteral("Togliere questi codici dall'elenco? Se la merce non è stata contata, "
                                                 "alla chiusura completa andrà a zero.")) == QMessageBox::Yes)
            salvaDaSistemare({});
        m_codice->setFocus();
    });
    m_fraPoco = new QTimer(this);
    m_fraPoco->setSingleShot(true);
    m_fraPoco->setInterval(500);
    connect(m_fraPoco, &QTimer::timeout, this, &DialogoInventari::aggiorna);

    m_soloDifferenze = new QCheckBox(QStringLiteral("Solo gli articoli con una differenza"), this);
    m_soloDifferenze->setObjectName("solo_differenze");
    layout->addWidget(m_soloDifferenze);

    m_righe = new TabellaServer({
        {"codice", QStringLiteral("Codice")},
        {"descrizione", QStringLiteral("Articolo")},
        {"contato", QStringLiteral("Contato"), ColonnaServer::Quantita},
        {"giacenza_teorica", QStringLiteral("Teorica"), ColonnaServer::Quantita},
        {"differenza", QStringLiteral("Differenza"), ColonnaServer::Quantita},
        {"valore", QStringLiteral("Valore € (al costo)"), ColonnaServer::Euro,
         [](const QJsonObject& r) { return Money::fromCents(valoreDifferenza(r)).toString(); }},
        {"numero_conte", QStringLiteral("Conte"), ColonnaServer::Intero},
        {"ultima_conta", QStringLiteral("Ultima conta"), ColonnaServer::DataOra},
    }, this);
    m_righe->setObjectName("righe_inventario");
    m_righe->testoVuoto = QStringLiteral("Nessun articolo contato");
    m_righe->evidenzia = [](const QJsonObject& r) { return r.value("differenza").toInteger() != 0; };
    layout->addWidget(m_righe, 1);

    m_totali = new QLabel(this);
    m_totali->setObjectName("totali_inventario");
    layout->addWidget(m_totali);

    auto* sotto = new QHBoxLayout;
    auto* singolo = new QPushButton(QStringLiteral("Rettifica un articolo…"), this);
    singolo->setToolTip(QStringLiteral("Corregge subito la giacenza di un solo articolo, senza aprire un inventario"));
    sotto->addWidget(singolo);
    sotto->addWidget(pulsanteEsporta(this, QStringLiteral("inventario"), [this] {
        return QList<FoglioXlsx>{m_righe->foglio(QStringLiteral("Inventario"))};
    }));
    auto* aggiornaBtn = pulsanteAggiorna(this);
    sotto->addWidget(aggiornaBtn);
    sotto->addStretch();
    auto* chiudiFinestra = new QDialogButtonBox(QDialogButtonBox::Close, this);
    sotto->addWidget(chiudiFinestra);
    layout->addLayout(sotto);

    connect(chiudiFinestra, &QDialogButtonBox::rejected, this, &QDialog::accept);
    connect(singolo, &QPushButton::clicked, this, &DialogoInventari::rettificaArticolo);
    connect(aggiornaBtn, &QPushButton::clicked, this, &DialogoInventari::aggiorna);
    connect(m_scelta, &QComboBox::currentIndexChanged, this, &DialogoInventari::mostraInventario);
    connect(m_nuovo, &QPushButton::clicked, this, &DialogoInventari::nuovoInventario);
    connect(m_chiudi, &QPushButton::clicked, this, &DialogoInventari::chiudiInventario);
    connect(m_annulla, &QPushButton::clicked, this, &DialogoInventari::annullaInventario);
    invioSoloNelCampo(this);
    connect(m_codice, &QLineEdit::returnPressed, this, &DialogoInventari::leggiCodice);
    connect(m_quantita, &QLineEdit::returnPressed, this, [this] { registraConta(); });
    connect(m_registra, &QPushButton::clicked, this, [this] { registraConta(); });
    connect(m_inTutto, &QPushButton::clicked, this, [this] { registraConta(true); });
    connect(m_togli, &QPushButton::clicked, this, &DialogoInventari::togliUltima);
    connect(m_uno, &QCheckBox::toggled, this, [this] { pulisciConta(); });
    connect(m_quantita, &QLineEdit::textEdited, this, [this](const QString& testo) {
        if (m_raffica == 0 || m_ultimoTasto.elapsed() > 80) {   // comincia una nuova scrittura
            m_quantitaPrima = m_quantitaScritta;
            m_inizioRaffica.start();
            m_raffica = 0;
        }
        ++m_raffica;
        m_ultimoTasto.start();
        m_quantitaScritta = testo;
    });
    m_client.rpc(QStringLiteral("ruolo_corrente"), {}, [io = QPointer<DialogoInventari>(this)](const RispostaServer& r) {
        if (!io || !r.ok())
            return;
        const QByteArray ruolo = r.corpo.trimmed();
        io->m_correggeTutti = ruolo.contains("amministratore") || ruolo.contains("responsabile");
    });
    connect(m_soloDifferenze, &QCheckBox::toggled, this, &DialogoInventari::caricaRighe);

    mostraInventario();
    aggiorna();
}

QJsonObject DialogoInventari::inventarioScelto() const
{
    const int i = m_scelta->currentIndex();
    return i >= 0 && i < m_inventari.size() ? m_inventari.at(i).toObject() : QJsonObject();
}

bool DialogoInventari::aperto() const
{
    return inventarioScelto().value("stato").toString() == QLatin1String("aperto");
}

void DialogoInventari::aggiorna()
{
    const QString prima = inventarioScelto().value("id").toString();
    QPointer<DialogoInventari> io(this);
    m_client.leggi(QStringLiteral("v_inventari?order=aperto_at.desc&limit=50"), [io, prima](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->m_stato->setText(QStringLiteral("Errore: %1").arg(r.errore));
            return;
        }
        io->m_inventari = r.json().array();
        const QSignalBlocker blocco(io->m_scelta);
        io->m_scelta->clear();
        int scelto = 0;
        for (int i = 0; i < io->m_inventari.size(); ++i) {
            const auto inv = io->m_inventari.at(i).toObject();
            io->m_scelta->addItem(testoInventario(inv));
            // Si resta sull'inventario di prima; altrimenti quello aperto, se c'è
            if (inv.value("id").toString() == prima || (prima.isEmpty() && inv.value("stato").toString() == QLatin1String("aperto")))
                scelto = i;
        }
        io->m_scelta->setCurrentIndex(io->m_inventari.isEmpty() ? -1 : scelto);
        io->mostraInventario();
    });
}

void DialogoInventari::mostraInventario()
{
    const auto inv = inventarioScelto();
    const bool c = aperto();
    const bool esisteAperto = std::any_of(m_inventari.cbegin(), m_inventari.cend(), [](const QJsonValue& v) {
        return v.toObject().value("stato").toString() == QLatin1String("aperto");
    });
    m_nuovo->setEnabled(!esisteAperto);
    m_nuovo->setToolTip(esisteAperto ? QStringLiteral("C'è già un inventario aperto: chiuderlo o annullarlo prima") : QString());
    m_chiudi->setEnabled(c);
    m_annulla->setEnabled(c);
    m_codice->setEnabled(c);
    m_uno->setEnabled(c);
    if (!c)
        m_ultimaConta.clear();
    m_togli->setVisible(!m_ultimaConta.isEmpty());
    if (!c || m_letto.isEmpty())
        pulisciConta();
    mostraDaSistemare();

    if (inv.isEmpty()) {
        m_stato->setText(QStringLiteral("Nessun inventario. Con <b>Nuovo inventario…</b> si conta tutto il negozio (o alcuni reparti) "
                                        "dalla gestione e dai palmari, poi si chiude registrando le differenze."));
        m_righe->mostra({});
        m_totali->clear();
        return;
    }
    QString reparti = QStringLiteral("tutto il negozio");
    if (inv.value("reparti").isArray() && !inv.value("reparti").toArray().isEmpty()) {
        QStringList n;
        for (const auto& r : inv.value("reparti").toArray())
            n << QString::number(r.toInt());
        reparti = QStringLiteral("reparti %1").arg(n.join(QStringLiteral(", ")));
    }
    QString testo = QStringLiteral("<b>%1</b> — %2. Aperto il %3 da %4.")
                        .arg(inv.value("descrizione").toString().toHtmlEscaped(), reparti, dataOra(inv.value("aperto_at")),
                             inv.value("aperto_da").toString().toHtmlEscaped());
    const QString stato = inv.value("stato").toString();
    if (stato == QLatin1String("aperto")) {
        testo += QStringLiteral(" <span style='color:%1'>Aperto: si conta dalla gestione e dai palmari. "
                                "Le vendite fatte dopo la conta di un articolo restano valide.</span>")
                     .arg(coloriAttuali().successo.name());
    } else if (stato == QLatin1String("chiuso")) {
        const auto rp = inv.value("riepilogo").toObject();
        testo += QStringLiteral(" Chiuso il %1: %2 articoli rettificati, %3 azzerati, differenza %4 €.")
                     .arg(dataOra(inv.value("chiuso_at")))
                     .arg(rp.value("articoli_rettificati").toInt())
                     .arg(rp.value("articoli_azzerati").toInt())
                     .arg(Money::fromCents(rp.value("valore_differenza").toInteger()).toString());
    } else {
        testo += QStringLiteral(" Annullato: nessuna giacenza è cambiata.");
    }
    m_stato->setText(testo);
    caricaRighe();
}

void DialogoInventari::caricaRighe()
{
    const QString id = inventarioScelto().value("id").toString();
    if (id.isEmpty())
        return;
    QString risorsa = QStringLiteral("v_inventario_righe?inventario_id=eq.%1&order=%2")
                          .arg(id, aperto() ? QStringLiteral("ultima_conta.desc") : QStringLiteral("descrizione"));
    if (m_soloDifferenze->isChecked())
        risorsa += QStringLiteral("&differenza=neq.0");
    QPointer<DialogoInventari> io(this);
    m_righe->carica(m_client, risorsa, [io](const QJsonArray& righe) {
        if (!io)
            return;
        qint64 valore = 0;
        int diverse = 0;
        for (const auto& v : righe) {
            const auto r = v.toObject();
            valore += valoreDifferenza(r);
            diverse += r.value("differenza").toInteger() != 0;
        }
        const auto inv = io->inventarioScelto();
        io->m_totali->setText(QStringLiteral("Articoli contati: %1 (conte %2) · con differenza: %3 · valore delle differenze: %4 € "
                                             "(al costo ultimo, negativo = ammanco)")
                                  .arg(inv.value("articoli_contati").toInt())
                                  .arg(inv.value("conte").toInt())
                                  .arg(diverse)
                                  .arg(Money::fromCents(valore).toString()));
    });
}

void DialogoInventari::nuovoInventario()
{
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Nuovo inventario"));
    auto* form = new QFormLayout(&d);
    auto* descrizione = new QLineEdit(QStringLiteral("Inventario del %1").arg(QDate::currentDate().toString(QStringLiteral("dd/MM/yyyy"))), &d);
    auto* tutto = new QCheckBox(QStringLiteral("Tutto il negozio"), &d);
    tutto->setChecked(true);
    auto* reparti = new QListWidget(&d);
    reparti->setEnabled(false);
    reparti->setMaximumHeight(160);
    auto* note = new QLineEdit(&d);
    form->addRow(QStringLiteral("Descrizione"), descrizione);
    form->addRow(QString(), tutto);
    form->addRow(QStringLiteral("Reparti"), reparti);
    form->addRow(QStringLiteral("Note"), note);
    auto* pulsanti = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    pulsanti->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Apri inventario"));
    form->addRow(pulsanti);
    connect(pulsanti, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(pulsanti, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(tutto, &QCheckBox::toggled, reparti, [reparti](bool t) { reparti->setEnabled(!t); });
    QPointer<QListWidget> lista(reparti);
    m_client.leggi(QStringLiteral("reparti?select=numero_rt,descrizione&order=numero_rt"), [lista](const RispostaServer& r) {
        if (!lista || !r.ok())
            return;
        for (const auto& v : r.json().array()) {
            const auto o = v.toObject();
            auto* item = new QListWidgetItem(o.value("descrizione").toString(), lista);
            item->setData(Qt::UserRole, o.value("numero_rt").toInt());
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Unchecked);
        }
    });
    if (d.exec() != QDialog::Accepted)
        return;

    QJsonObject p{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                  {"descrizione", descrizione->text().trimmed()}};
    if (!note->text().trimmed().isEmpty())
        p.insert("note", note->text().trimmed());
    if (!tutto->isChecked()) {
        QJsonArray scelti;
        for (int i = 0; i < reparti->count(); ++i)
            if (reparti->item(i)->checkState() == Qt::Checked)
                scelti.append(reparti->item(i)->data(Qt::UserRole).toInt());
        if (scelti.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Nuovo inventario"), QStringLiteral("Scegliere almeno un reparto."));
            return;
        }
        p.insert("reparti", scelti);
    }
    QPointer<DialogoInventari> io(this);
    m_client.rpc(QStringLiteral("apri_inventario"), {{"p", p}}, [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, QStringLiteral("Nuovo inventario"), r);
            return;
        }
        io->m_scelta->clear();   // si sceglie quello appena aperto
        io->m_inventari = {};
        io->aggiorna();
        io->m_codice->setFocus();
    });
}

void DialogoInventari::chiudiInventario()
{
    const auto inv = inventarioScelto();
    if (!aperto())
        return;
    QMessageBox domanda(QMessageBox::Question, QStringLiteral("Chiudi inventario"),
                        QStringLiteral("Chiudere \"%1\" e registrare le differenze nelle giacenze?\n\n"
                                       "Articoli contati: %2. Dopo la chiusura le rettifiche restano nel magazzino "
                                       "(si correggono solo con un altro inventario).")
                            .arg(inv.value("descrizione").toString())
                            .arg(inv.value("articoli_contati").toInt()),
                        QMessageBox::Yes | QMessageBox::Cancel, this);
    domanda.button(QMessageBox::Yes)->setText(QStringLiteral("Chiudi e registra"));
    auto* azzera = new QCheckBox(QStringLiteral("Azzera gli articoli non contati (inventario completo: quello che non è stato "
                                                "contato non c'è più)"), &domanda);
    azzera->setObjectName("azzera_non_contati");
    domanda.setCheckBox(azzera);
    if (domanda.exec() != QMessageBox::Yes)
        return;
    if (azzera->isChecked()
        && QMessageBox::warning(this, QStringLiteral("Azzera non contati"),
                                QStringLiteral("Tutti gli articoli attivi %1 con una giacenza ma senza conta andranno a zero. "
                                               "Confermare solo se il conteggio è davvero completo.")
                                    .arg(inv.value("reparti").toArray().isEmpty() ? QStringLiteral("del negozio")
                                                                                   : QStringLiteral("dei reparti dell'inventario")),
                                QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes)
        return;

    QPointer<DialogoInventari> io(this);
    m_client.rpc(QStringLiteral("chiudi_inventario"),
                 {{"p_inventario_id", inv.value("id").toString()}, {"p_azzera_non_contati", azzera->isChecked()}},
                 [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            mostraErroreServer(io, QStringLiteral("Chiudi inventario"), r);
            return;
        }
        const auto rp = r.json().object();
        QMessageBox::information(io, QStringLiteral("Inventario chiuso"),
                                 QStringLiteral("Articoli contati: %1\nRettificati: %2\nAzzerati: %3\nValore delle differenze: %4 €")
                                     .arg(rp.value("articoli_contati").toInt())
                                     .arg(rp.value("articoli_rettificati").toInt())
                                     .arg(rp.value("articoli_azzerati").toInt())
                                     .arg(Money::fromCents(rp.value("valore_differenza").toInteger()).toString()));
        io->aggiorna();
    });
}

void DialogoInventari::annullaInventario()
{
    const auto inv = inventarioScelto();
    if (!aperto())
        return;
    if (QMessageBox::question(this, QStringLiteral("Annulla inventario"),
                              QStringLiteral("Annullare \"%1\"? Le conte restano registrate ma nessuna giacenza cambia.")
                                  .arg(inv.value("descrizione").toString())) != QMessageBox::Yes)
        return;
    QPointer<DialogoInventari> io(this);
    m_client.rpc(QStringLiteral("annulla_inventario"), {{"p_inventario_id", inv.value("id").toString()}},
                 [io](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok())
            mostraErroreServer(io, QStringLiteral("Annulla inventario"), r);
        io->aggiorna();
    });
}

void DialogoInventari::messaggio(const QString& testo, bool errore)
{
    m_esito->setStyleSheet(QStringLiteral("font-size: 14pt; font-weight: bold; color: %1;")
                               .arg((errore ? coloriAttuali().pericolo : coloriAttuali().successo).name()));
    m_esito->setText(testo);
    if (errore)
        QApplication::beep();   // chi gira con la pistola non guarda sempre lo schermo
}

// Pronti per il prossimo codice. Non sposta il cursore: lo fa chi ha appena registrato.
void DialogoInventari::pulisciConta()
{
    const bool c = aperto();
    m_letto = {};
    m_conteDiPrima.clear();
    m_articolo->setText(!c ? QString()
                        : m_uno->isChecked() ? QStringLiteral("Passa la pistola su ogni pezzo")
                                             : QStringLiteral("Leggi un codice"));
    m_quantita->clear();
    m_quantitaScritta.clear();
    m_raffica = 0;
    m_unita->clear();
    m_gia->clear();
    m_registra->setText(QStringLiteral("Conta"));
    m_quantita->setEnabled(false);
    m_registra->setEnabled(false);
    m_inTutto->setVisible(false);
}

void DialogoInventari::leggiCodice()
{
    const QString codice = m_codice->text().trimmed();
    if (codice.isEmpty() || !aperto())
        return;
    m_codice->clear();   // subito pronto per il prossimo
    if (m_uno->isChecked()) {
        contaUno(codice);
        return;
    }
    pulisciConta();
    m_articolo->setText(QStringLiteral("Cerco %1…").arg(codice));
    const int questa = ++m_ricerca;
    QPointer<DialogoInventari> io(this);
    cercaArticoloServer(m_client, codice, this, [io, codice, questa](std::optional<QJsonObject> a, const QString& errore) {
        if (!io || questa != io->m_ricerca)
            return;
        if (a) {
            io->mostraArticolo(*a);
            return;
        }
        io->pulisciConta();
        if (errore.isEmpty()) {
            io->salvaDaSistemare(io->daSistemare() << codice);
            io->messaggio(QStringLiteral("%1 non trovato: è fra i codici da sistemare").arg(codice), true);
        } else {
            io->messaggio(QStringLiteral("%1 non letto: %2").arg(codice, errore), true);
        }
    });
}

void DialogoInventari::mostraArticolo(const QJsonObject& articolo)
{
    m_letto = articolo;
    m_idConta = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_articolo->setText(articolo.value("descrizione").toString());
    m_unita->setText(articolo.value("unita").toString().toLower());
    m_esito->clear();
    m_quantita->setEnabled(true);
    m_registra->setEnabled(true);
    m_quantita->setFocus();
    leggiGiaContato();
}

void DialogoInventari::leggiGiaContato()
{
    QPointer<DialogoInventari> io(this);
    const QString conta = m_idConta;
    m_client.leggi(QStringLiteral("inventari_conte?inventario_id=eq.%1&articolo_id=eq.%2&annullata=is.false&select=id,quantita,operatori(nome)")
                       .arg(inventarioScelto().value("id").toString(), m_letto.value("id").toString()),
                   [io, conta](const RispostaServer& r) {
        if (!io || !r.ok() || io->m_letto.isEmpty() || io->m_idConta != conta)
            return;
        qint64 totale = 0;
        QStringList chi;
        for (const auto& v : r.json().array()) {
            const auto o = v.toObject();
            io->m_conteDiPrima << o.value("id").toString();
            totale += o.value("quantita").toInteger();
            chi << o.value("operatori").toObject().value("nome").toString();
        }
        if (io->m_conteDiPrima.isEmpty())
            return;
        chi.removeDuplicates();
        chi.removeAll(QString());
        io->m_gia->setStyleSheet(QStringLiteral("font-size: 13pt; font-weight: bold; color: %1;").arg(coloriAttuali().avviso.name()));
        io->m_gia->setText(QStringLiteral("Già contato: %1 %2%3")
                               .arg(Quantita::fromMillesimi(totale).toString(), io->m_letto.value("unita").toString().toLower(),
                                    chi.isEmpty() ? QString() : QStringLiteral(" · ") + chi.join(QStringLiteral(", "))));
        io->m_registra->setText(QStringLiteral("Aggiungi"));
        io->m_inTutto->setVisible(true);
        io->m_inTutto->setEnabled(io->m_correggeTutti);
        io->m_inTutto->setToolTip(io->m_correggeTutti ? QStringLiteral("Annulla le conte di prima: vale solo questo numero")
                                                      : QStringLiteral("Lo corregge il responsabile"));
    });
}

// Un codice letto mentre il cursore è sulla quantità diventerebbe milioni di pezzi
bool DialogoInventari::lettaDallaPistola(const QString& testo) const
{
    if (cifre(testo) > 6)
        return true;
    return m_raffica >= 4 && testo == m_quantitaScritta && m_inizioRaffica.elapsed() < m_raffica * 25;
}

void DialogoInventari::registraConta(bool inTutto)
{
    if (m_inCorso || m_letto.isEmpty())   // doppio Invio
        return;
    const QString testo = m_quantita->text().trimmed();
    if (lettaDallaPistola(testo)) {
        const QString prima = cifre(m_quantitaPrima) > 6 ? QString() : m_quantitaPrima;
        m_quantita->setText(prima);
        m_quantitaScritta = prima;
        m_raffica = 0;
        messaggio(prima.isEmpty() ? QStringLiteral("Prima scrivi quanti ne hai, poi leggi il prossimo codice")
                                  : QStringLiteral("Prima conferma la quantità con Invio, poi leggi il prossimo codice"), true);
        return;
    }
    const auto q = quantitaScritta(testo);
    if (!q || *q < Quantita()) {
        messaggio(testo.isEmpty() ? QStringLiteral("Scrivi quanti ne hai (0 se non ce n'è)") : QStringLiteral("Quantità non valida"), true);
        return;
    }
    m_inCorso = true;
    const QStringList diPrima = inTutto ? m_conteDiPrima : QStringList();
    QPointer<DialogoInventari> io(this);
    invia(m_letto, q->millesimi(), m_idConta, [io, diPrima](const QString& errore) {
        if (!io)
            return;
        if (!errore.isEmpty()) {   // articolo e quantità restano: si riprova con Invio
            io->m_inCorso = false;
            return;
        }
        io->annullaConte(diPrima, [io, diPrima](const QString& e) {
            if (!io)
                return;
            io->m_inCorso = false;
            if (!e.isEmpty())
                io->messaggio(QStringLiteral("La conta di prima non è stata tolta: %1").arg(e), true);
            else if (!diPrima.isEmpty())
                io->messaggio(QStringLiteral("%1: corretto").arg(io->m_ultimaDescrizione));
            io->pulisciConta();
            io->m_codice->setFocus();
        });
    });
}

void DialogoInventari::contaUno(const QString& codice)
{
    QPointer<DialogoInventari> io(this);
    cercaArticoloServer(m_client, codice, this, [io, codice](std::optional<QJsonObject> a, const QString& errore) {
        if (!io)
            return;
        const auto metti = [io, codice](const QString& perche) {   // nessuna lettura va persa in silenzio
            io->salvaDaSistemare(io->daSistemare() << codice);
            io->messaggio(QStringLiteral("%1 %2: è fra i codici da sistemare").arg(codice, perche), true);
        };
        if (!a) {
            metti(errore.isEmpty() ? QStringLiteral("non trovato") : QStringLiteral("non contato"));
            return;
        }
        if (a->value("unita").toString().compare(QLatin1String("pz"), Qt::CaseInsensitive) != 0) {
            metti(QStringLiteral("(%1) non si conta a pezzi").arg(a->value("descrizione").toString()));
            return;
        }
        io->invia(*a, 1000, QUuid::createUuid().toString(QUuid::WithoutBraces), [metti](const QString& e) {
            if (!e.isEmpty())
                metti(QStringLiteral("non contato"));
        });
    });
}

void DialogoInventari::invia(const QJsonObject& articolo, qint64 millesimi, const QString& idConta,
                             std::function<void(const QString& errore)> fatto)
{
    // Senza ubicazione, come i palmari
    const QJsonObject p{{"id", idConta},
                        {"inventario_id", inventarioScelto().value("id").toString()},
                        {"articolo_id", articolo.value("id").toString()},
                        {"quantita", millesimi}};
    const QString descrizione = articolo.value("descrizione").toString(), unita = articolo.value("unita").toString().toLower();
    QPointer<DialogoInventari> io(this);
    m_client.rpc(QStringLiteral("registra_conta"), {{"p", p}}, [io, idConta, descrizione, unita, fatto](const RispostaServer& r) {
        if (!io)
            return;
        if (!r.ok()) {
            io->messaggio(QStringLiteral("%1 non contato: %2").arg(descrizione, r.errore), true);
            fatto(r.errore.isEmpty() ? QStringLiteral("errore") : r.errore);
            return;
        }
        const qint64 totale = QString::fromUtf8(r.corpo).trimmed().toLongLong();
        io->m_ultimaConta = idConta;
        io->m_ultimaDescrizione = descrizione;
        io->m_togli->setVisible(true);
        io->messaggio(QStringLiteral("%1: contati in tutto %2 %3").arg(descrizione, Quantita::fromMillesimi(totale).toString(), unita));
        fatto({});
        io->m_fraPoco->start();
    });
}

void DialogoInventari::annullaConte(QStringList ids, std::function<void(const QString& errore)> fatto)
{
    if (ids.isEmpty()) {
        fatto({});
        return;
    }
    const QString id = ids.takeFirst();
    QPointer<DialogoInventari> io(this);
    m_client.rpc(QStringLiteral("annulla_conta"), {{"p_conta_id", id}}, [io, ids, fatto](const RispostaServer& r) {
        if (!io)
            return;
        if (r.ok())
            io->annullaConte(ids, fatto);
        else
            fatto(r.errore);
        io->m_fraPoco->start();
    });
}

void DialogoInventari::togliUltima()
{
    if (m_ultimaConta.isEmpty())
        return;
    const QString descrizione = m_ultimaDescrizione;
    QPointer<DialogoInventari> io(this);
    m_togli->setVisible(false);
    annullaConte({std::exchange(m_ultimaConta, QString())}, [io, descrizione](const QString& errore) {
        if (!io)
            return;
        io->messaggio(errore.isEmpty() ? QStringLiteral("%1: tolta l'ultima conta").arg(descrizione)
                                       : QStringLiteral("Conta non tolta: %1").arg(errore), !errore.isEmpty());
        io->m_codice->setFocus();
    });
}

// I codici letti e non contati, tenuti su questo computer finché non si sistemano
QStringList DialogoInventari::daSistemare() const
{
    return QSettings().value(QStringLiteral("inventario/da_sistemare/%1").arg(inventarioScelto().value("id").toString())).toStringList();
}

void DialogoInventari::salvaDaSistemare(const QStringList& codici)
{
    const QString chiave = QStringLiteral("inventario/da_sistemare/%1").arg(inventarioScelto().value("id").toString());
    if (codici.isEmpty())
        QSettings().remove(chiave);
    else
        QSettings().setValue(chiave, codici);
    mostraDaSistemare();
}

void DialogoInventari::mostraDaSistemare()
{
    // Lo stesso codice letto più volte si scrive una volta sola, con quante
    QStringList testi;
    const QStringList codici = aperto() ? daSistemare() : QStringList();
    QStringList diversi = codici;
    diversi.removeDuplicates();
    for (const auto& c : std::as_const(diversi))
        testi << (codici.count(c) > 1 ? QStringLiteral("%1 (%2 volte)").arg(c).arg(codici.count(c)) : c);
    m_riquadroSistemare->setVisible(!testi.isEmpty());
    m_sistemare->setText(QStringLiteral("<b>Codici da sistemare:</b> %1").arg(testi.join(QStringLiteral(", ")).toHtmlEscaped()));
}

} // namespace mdr
