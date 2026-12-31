#include "finestracassa.h"

#include "aspettocassa.h"
#include "dialogofattura.h"
#include "dialogooperatore.h"
#include "locale/archiviolocale.h"
#include "locale/clientserver.h"
#include "locale/sincronizzatore.h"
#include "personalizzacassa.h"
#include "schermocliente.h"
#include "vistaaspetto.h"
#include "vistacassa.h"
#include "vistaimpostazioni.h"
#include "vistavendite.h"
#include "stile.h"

#include <QCloseEvent>
#include <QLabel>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QStatusBar>
#include <QTabWidget>

namespace mdr {

FinestraCassa::FinestraCassa(ArchivioLocale& archivio, OperazioniCassa& operazioni, Impostazioni impostazioni,
                             QString fileImpostazioni, QString infoPostazione, QWidget* parent)
    : FinestraBase(Postazione::Cassa, archivio, impostazioni, fileImpostazioni,
                   std::move(infoPostazione), parent)
    , m_archivioCassa(archivio)
    , m_op(operazioni)
    , m_fileImpostazioni(std::move(fileImpostazioni))
{
    setWindowTitle(QStringLiteral("Mondo del Risparmio — Cassa"));
    m_op.impostaTerminale(impostazioni.terminale);
    m_terminale = impostazioni.terminale;

    m_cassa = new VistaCassa(archivio, operazioni, schede());
    if (!m_fileImpostazioni.isEmpty())
        m_cassa->impostaCartellaGiornale(QFileInfo(m_fileImpostazioni).absoluteDir().filePath(QStringLiteral("giornale")));
    m_vendite = new VistaVendite(archivio, operazioni, schede());
    aggiungiScheda(m_cassa, QStringLiteral("Cassa"), QStringLiteral("cassa"));
    aggiungiScheda(m_vendite, QStringLiteral("Vendite"), QStringLiteral("vendite"));

    // Aspetto della postazione: tema, testo, disposizione, tasti reparto e tasti rapidi
    const auto aspetto = AspettoCassa::carica(m_fileImpostazioni);
    m_schermoCliente = new SchermoCliente(this);
    connect(m_cassa, &VistaCassa::scontrinoCambiato, m_schermoCliente, &SchermoCliente::mostra);
    connect(m_cassa, &VistaCassa::venditaConclusa, m_schermoCliente, &SchermoCliente::mostraFine);
    applicaAspetto(aspetto);
    m_aspetto = new VistaAspetto(archivio, aspetto, schede());
    aggiungiScheda(m_aspetto, QStringLiteral("Aspetto"), QStringLiteral("aspetto"));
    connect(m_aspetto, &VistaAspetto::aspettoCambiato, this, [this](const AspettoCassa& a) {
        applicaAspetto(a);
        a.salva(m_fileImpostazioni);
    });
    connect(m_aspetto, &VistaAspetto::personalizza, this, &FinestraCassa::personalizza);
    connect(m_cassa, &VistaCassa::resoRichiesto, this, [this] {
        const auto scelta = m_vendite->chiediResoCambio();
        if (!scelta) {
            m_cassa->attiva();
            return;
        }
        schede()->setCurrentWidget(m_vendite);
        m_vendite->prepara(*scelta);
    });
    connect(m_cassa, &VistaCassa::fatturaRichiesta, this, [this](bool ultimo) {
        if (ultimo) {
            fattura();
            return;
        }
        schede()->setCurrentWidget(m_vendite);
        m_vendite->prepara(VistaVendite::Scopo::Fattura);
    });
    // Codice a barre di uno scontrino letto alla cassa: si apre quello scontrino, coi tasti Reso e Cambio sotto
    connect(m_cassa, &VistaCassa::scontrinoLetto, this, [this](const QString& codice) {
        schede()->setCurrentWidget(m_vendite);
        m_vendite->prepara(VistaVendite::Scopo::Scegli);
        m_vendite->cerca(codice);
    });
    connect(m_vendite, &VistaVendite::cambioScelto, this, [this](const CambioMerce& c) {
        schede()->setCurrentWidget(m_cassa);
        m_cassa->iniziaCambio(c);
    });
    connect(m_vendite, &VistaVendite::fatturaRichiesta, this, [this](const QUuid& id) { fattura(id); });
    connect(m_vendite, &VistaVendite::finito, this, [this] {
        schede()->setCurrentWidget(m_cassa);
        m_cassa->attiva();
    });
    connect(schede(), &QTabWidget::currentChanged, m_vendite, [this] {
        if (schede()->currentWidget() != m_vendite)
            m_vendite->finePreparazione();
    });
    connect(m_cassa, &VistaCassa::aspettoRichiesto, this, [this] { schede()->setCurrentWidget(m_aspetto); });

    m_statoTerminale = new QLabel(this);
    m_statoCoda = new QLabel(this);
    m_statoOperatore = new QLabel(this);
    m_avviso = new QLabel(this);
    m_avviso->setStyleSheet(QStringLiteral("color: %1; font-weight: bold;").arg(coloriAttuali().pericolo.name()));
    m_addestramento = new QLabel(this);
    m_addestramento->setObjectName("rt_addestramento");
    m_addestramento->setStyleSheet(QStringLiteral("background: #c62828; color: white; font-weight: bold; padding: 2px 8px;"));
    statusBar()->addWidget(m_addestramento);
    aggiornaAvvisoRt();
    if (m_op.rt().modalitaProva())
        m_cassa->log(QStringLiteral("ATTENZIONE: MODALITÀ PROVA, si stampano documenti NON fiscali e le vendite "
                                    "NON vengono registrate (registro: cartella registratore)"));
    else if (m_op.rt().inAddestramento())
        m_cassa->log(QStringLiteral("ATTENZIONE: registratore in modalità addestramento, documenti non fiscali"));
    else if (m_op.rt().simulato())
        m_cassa->log(QStringLiteral("ATTENZIONE: nessun registratore collegato (simulatore), non esce nessuno scontrino"));
    statusBar()->addPermanentWidget(m_avviso);
    statusBar()->addPermanentWidget(m_statoOperatore);
    statusBar()->addPermanentWidget(m_statoCoda);
    statusBar()->addPermanentWidget(m_statoTerminale);

    connect(m_cassa, &VistaCassa::operatoreCambiato, this, &FinestraCassa::aggiornaStato);
    connect(m_cassa, &VistaCassa::statoRtCambiato, this, &FinestraCassa::aggiornaStato);
    connect(m_cassa, &VistaCassa::documentoEmesso, this, [this] {
        aggiornaStato();
        sincronizzaPresto();
    });
    connect(m_vendite, &VistaVendite::documentoEmesso, this, [this] {
        m_cassa->log(QStringLiteral("Annullo o reso emesso dal giornale vendite"));
        aggiornaStato();
        sincronizzaPresto();
    });

    // Dopo la chiusura Z è il momento giusto per installare un aggiornamento.
    connect(m_cassa, &VistaCassa::chiusuraEseguita, this, &FinestraCassa::proponiAggiornamento);

    completa();
    m_cassa->attiva();
}

void FinestraCassa::applicaAspetto(const AspettoCassa& a)
{
    applicaTema(a.tema);
    m_cassa->applicaAspetto(a);
    m_schermoCliente->impostaMessaggio(a.messaggioCliente);
    m_schermoCliente->mostra(m_cassa->carrello());
    if (!a.schermoCliente)
        m_schermoCliente->hide();
    else if (!m_schermoCliente->apriSulSecondoSchermo())
        m_cassa->log(QStringLiteral("Schermata cliente: collegare un secondo monitor"));
}

PersonalizzaCassa* FinestraCassa::finestraPersonalizza() const
{
    return m_personalizza;
}

void FinestraCassa::fattura(const QUuid& vendita)
{
    std::optional<VenditaLocale> v;
    if (!vendita.isNull()) {
        v = m_archivioCassa.vendita(vendita);
    } else {
        for (const auto& una : m_archivioCassa.vendite(QDate::currentDate()))
            if (una.tipo == QLatin1String("vendita") && una.stato == QLatin1String("completata")) {
                v = una;
                break;
            }
    }
    const QString titolo = QStringLiteral("Fattura");
    if (!v || v->tipo != QLatin1String("vendita") || v->stato != QLatin1String("completata")) {
        QMessageBox::information(this, titolo,
                                 vendita.isNull() ? QStringLiteral("Oggi non c'è ancora nessuno scontrino: prima si incassa, poi si fa la fattura.")
                                                  : QStringLiteral("La fattura si fa solo di una vendita, non di un reso o di uno scontrino annullato."));
        return;
    }
    if (!assicuraOperatore(this, m_archivioCassa, m_op))
        return;
    DialogoFattura d(m_archivioCassa, *findChild<Sincronizzatore*>(), *v, this);
    if (eseguiFattura(d) == QDialog::Accepted) {
        m_cassa->log(QStringLiteral("Fattura %1 dello scontrino %2-%3")
                         .arg(d.numero()).arg(v->azzeramento, 4, 10, QLatin1Char('0')).arg(v->numero, 4, 10, QLatin1Char('0')));
        QMessageBox fatto(QMessageBox::Information, titolo,
                          QStringLiteral("<h2>Fattura %1</h2><p>È salvata sul server. L'invio all'Agenzia delle Entrate parte da solo "
                                         "quando le fatture elettroniche sono collegate: lo stato si vede in Gestione, scheda Fatture.</p>")
                              .arg(d.numero()), QMessageBox::Ok, this);
        eseguiFattura(fatto);
        schede()->setCurrentWidget(m_cassa);
    }
    if (schede()->currentWidget() == m_cassa)
        m_cassa->attiva();
}

void FinestraCassa::personalizza()
{
    if (m_cassa->aLinguette())
        return;   // posti fissi: si trascina solo la schermata a colonne
    if (m_personalizza) {
        m_personalizza->show();
        m_personalizza->raise();
        m_personalizza->activateWindow();
        return;
    }
    // Si torna sulla cassa e si trascina lì (ModificaSchermata); la finestrella con le altre
    // impostazioni parte nascosta e si apre dal tasto "Altre impostazioni…" della barra in basso.
    schede()->setCurrentWidget(m_cassa);
    auto* d = new PersonalizzaCassa(m_cassa->aspetto(), this);
    m_personalizza = d;
    m_cassa->impostaModifica(true);
    connect(m_cassa, &VistaCassa::aspettoTrascinato, d, &PersonalizzaCassa::mostra);
    connect(m_cassa, &VistaCassa::altreImpostazioni, d, [this, d] {
        d->move(mapToGlobal(QPoint(std::max(0, width() - d->sizeHint().width() - 10), 40)));
        d->show();
        d->raise();
        d->activateWindow();
    });
    connect(m_cassa, &VistaCassa::modificaFinita, d, [d](bool salva) {
        if (salva)
            d->salva();
        else
            d->reject();
    });
    connect(d, &QDialog::finished, this, [this, d] {
        m_cassa->impostaModifica(false);
        d->deleteLater();
    });
    connect(d, &PersonalizzaCassa::anteprima, this, [this](const AspettoCassa& a) {
        applicaTema(a.tema);
        m_cassa->applicaAspetto(a);
    });
    connect(d, &PersonalizzaCassa::salvato, this, [this](const AspettoCassa& a) {
        applicaAspetto(a);
        a.salva(m_fileImpostazioni);
        m_aspetto->mostra(a);
        m_cassa->log(QStringLiteral("Schermata della cassa personalizzata"));
    });
    connect(d, &PersonalizzaCassa::annullato, this, [this](const AspettoCassa& originale) { applicaAspetto(originale); });
}

void FinestraCassa::impostazioniApplicate(const Impostazioni& imp)
{
    m_op.impostaTerminale(imp.terminale);
    m_terminale = imp.terminale;
}

void FinestraCassa::sincronizzazioneTerminata(bool ok, int inviate, int /*articoli*/)
{
    if (ok)
        controllaServer();
    if (ok) {
        m_cassa->aggiornaReparti();
        m_cassa->aggiornaPromozioni();
    }
    if (inviate > 0)
        m_vendite->aggiorna();
}

void FinestraCassa::aggiornaAvvisoRt()
{
    // Sempre in vista: una cassa che non emette scontrini fiscali non deve sembrare normale.
    const bool prova = m_op.rt().modalitaProva();
    const bool addestramento = m_op.rt().inAddestramento();
    const bool simulato = m_op.rt().simulato();
    if (prova) {
        m_addestramento->setText(QStringLiteral("PROVA: scontrini NON fiscali"));
        m_addestramento->setToolTip(QStringLiteral("Il registratore stampa documenti gestionali di prova. Per vendere "
                                                   "togliere la modalità prova (Impostazioni > Registratore) e "
                                                   "riavviare la cassa."));
    } else if (addestramento) {
        m_addestramento->setText(QStringLiteral("REGISTRATORE IN ADDESTRAMENTO: gli scontrini NON sono fiscali"));
        m_addestramento->setToolTip(QStringLiteral("Il registratore è in modalità addestramento: toglierla "
                                                   "prima di vendere."));
    } else if (simulato) {
        m_addestramento->setText(QStringLiteral("SIMULATORE: NON esce nessuno scontrino"));
        m_addestramento->setToolTip(QStringLiteral("Nessun registratore collegato: la cassa è in prova. Per vendere, "
                                                   "impostare l'indirizzo del registratore in Impostazioni e riavviare."));
    }
    m_addestramento->setVisible(prova || addestramento || simulato);
}

void FinestraCassa::aggiornaStato()
{
    aggiornaAvvisoRt();
    // Senza matricola il registratore non ha mai risposto: si dice chiaro, in rosso
    const QString matricola = m_op.rt().matricola();
    const bool rtAssente = matricola.isEmpty() || m_cassa->avvisoRtVisibile();
    m_statoTerminale->setText(rtAssente ? QStringLiteral("Terminale %1 · registratore non collegato").arg(m_op.terminale())
                                        : QStringLiteral("Terminale %1 · %2 %3").arg(m_op.terminale(), m_op.rt().nome(), matricola));
    m_statoTerminale->setStyleSheet(rtAssente ? QStringLiteral("color: %1; font-weight: bold;").arg(coloriAttuali().pericolo.name()) : QString());
    const QString nomeRt = QStringLiteral("%1 %2").arg(m_op.rt().nome(), matricola);
    if (rtAssente)
        vistaImpostazioni()->impostaStatoRegistratore(QStringLiteral("Non risponde"), QStringLiteral("È acceso? Il cavo di rete è attaccato?"), false);
    else if (m_op.rt().simulato())
        vistaImpostazioni()->impostaStatoRegistratore(QStringLiteral("Simulatore"), QStringLiteral("Non esce nessuno scontrino."), false);
    else if (m_op.rt().modalitaProva() || m_op.rt().inAddestramento())
        vistaImpostazioni()->impostaStatoRegistratore(QStringLiteral("In prova"), QStringLiteral("Gli scontrini NON sono fiscali."), false);
    else
        vistaImpostazioni()->impostaStatoRegistratore(QStringLiteral("Pronto"), nomeRt, true);
    const int coda = archivio().contaDaInviare();
    const int rifiutate = archivio().contaDaVerificare();
    QString testo = coda == 0   ? QStringLiteral("Nessuna operazione in coda")
                  : coda == 1   ? QStringLiteral("1 operazione da inviare")
                                : QStringLiteral("%1 operazioni da inviare").arg(coda);
    if (rifiutate > 0)
        testo += rifiutate == 1 ? QStringLiteral(" · 1 RIFIUTATA dal server (vedi Vendite)")
                                : QStringLiteral(" · %1 RIFIUTATE dal server (vedi Vendite)").arg(rifiutate);
    m_statoCoda->setText(testo);
    // Le vendite non ancora sul server restano solo su questo PC: si devono vedere.
    m_statoCoda->setStyleSheet(coda == 0 && rifiutate == 0 ? QString() : QStringLiteral("color: %1; font-weight: bold;").arg(coloriAttuali().pericolo.name()));
    const auto operatore = archivio().operatorePerId(m_op.operatore());
    m_statoOperatore->setText(operatore ? QStringLiteral("Operatore: %1").arg(operatore->nome)
                              : archivio().contaOperatori() > 0 ? QStringLiteral("Nessun operatore (F1)")
                                                                : QString());
    FinestraBase::aggiornaStato();
}

bool FinestraCassa::puoInstallareAggiornamento(QString* motivo)
{
    if (!m_cassa->scontrinoAperto())
        return true;
    if (motivo)
        *motivo = QStringLiteral("Chiudere prima gli scontrini in corso.");
    return false;
}

void FinestraCassa::controllaServer()
{
    QPointer<FinestraCassa> io(this);
    // Gli scontrini prendono l'ora della cassa: oltre un minuto di differenza va corretta.
    client().rpc(QStringLiteral("ora_server"), {}, [io](const RispostaServer& r) {
        if (!io || !r.ok())
            return;
        QString testo = QString::fromUtf8(r.corpo).trimmed();
        testo.remove(QLatin1Char('"'));
        const auto server = Sincronizzatore::leggiMarcatore(testo);
        if (!server.isValid())
            return;
        const qint64 scarto = server.secsTo(QDateTime::currentDateTimeUtc());
        io->m_avviso->setText(std::abs(scarto) > 60
                                  ? QStringLiteral("OROLOGIO DELLA CASSA SBAGLIATO di %1 minuti")
                                        .arg(std::abs(scarto) / 60.0, 0, 'f', 1)
                                  : QString());
    });
    // Il server deve conoscere questo PC come la cassa configurata qui.
    client().rpc(QStringLiteral("terminale_corrente"), {}, [io](const RispostaServer& r) {
        if (!io || !r.ok())
            return;
        QString t = QString::fromUtf8(r.corpo).trimmed();
        t.remove(QLatin1Char('"'));
        if (t != QLatin1String("null") && !t.isEmpty() && t != io->m_terminale)
            io->m_avviso->setText(QStringLiteral("Per il server questa è %1, ma qui è configurata %2: Impostazioni > Collega la cassa").arg(t, io->m_terminale));
    });
}

void FinestraCassa::schedaAttivata(QWidget* scheda)
{
    if (scheda == m_cassa)
        m_cassa->attiva();
    else if (scheda == m_vendite)
        m_vendite->aggiorna();
    else if (scheda == m_aspetto)
        m_aspetto->mostra(m_cassa->aspetto());   // reparti aggiornati dalla sincronizzazione
}

void FinestraCassa::closeEvent(QCloseEvent* e)
{
    if (m_cassa->scontrinoAperto()
        && QMessageBox::question(this, QStringLiteral("Esci"),
                                 QStringLiteral("C'è uno scontrino in corso che andrà perso. Uscire comunque?"))
               != QMessageBox::Yes) {
        e->ignore();
        return;
    }
    e->accept();
}

} // namespace mdr
