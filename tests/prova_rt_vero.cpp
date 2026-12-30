// Prova del driver Custom sul registratore VERO (K3-F RT). Non è un test automatico (non sta in
// ctest): si lancia dal PC collegato in rete al registratore e scrive ogni scambio XML in un file,
// per correggere il driver con le risposte vere.
//
// Aperto senza argomenti (doppio clic, ProvaRegistratore.bat) mostra una finestra con le prove.
// Da riga di comando:
//   mdr-prova-rt 192.168.1.50                           solo letture (informazioni e stato)
//   mdr-prova-rt 192.168.1.50 --non-fiscale             + stampa non fiscale di prova
//   mdr-prova-rt 192.168.1.50 --cassetto                + apertura del cassetto
//   mdr-prova-rt 192.168.1.50 --controlla 0042-0008 --data 29/12/2026
//                                                       + chiede se conosce quello scontrino (reso e annullo)
//   mdr-prova-rt 192.168.1.50 --addestramento           + vendite, reso, annullo, ristampa, cassetto
//   mdr-prova-rt 192.168.1.50 --addestramento --chiusura  + chiusura Z alla fine
//   mdr-prova-rt https://192.168.1.50                   HTTPS (certificato autofirmato accettato)
//   opzioni: --aliquote "2200=1;1000=2"  --pagamenti "contanti=1;carta=3/1"
//            --utente <utente> --password <password>   (autenticazione HTTP Basic, se richiesta)
//            --cartella <dove scrivere il registro> (predefinita: Documenti\prova-rt)
//            --utente <u> --password <p>   servizio XML con password (sul K3-F: la matricola)
//
// Letture, controllo di uno scontrino, stampa non fiscale e cassetto non emettono documenti fiscali: si possono fare anche col
// registratore in servizio. Le vendite di prova si fanno SOLO in modalità addestramento: senza
// --addestramento non si emette nessun documento fiscale, e anche con --addestramento il programma
// si ferma se il registratore non dice di esserlo (salvo --forza).
#include "fiscal/customxml.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateEdit>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <cstdio>
#include <functional>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace mdr;

namespace {

struct OpzioniProva {
    QString indirizzo;
    bool nonFiscale = false;
    bool cassetto = false;
    bool addestramento = false;   // vendite, reso, annullo, ristampa (documenti fiscali)
    bool chiusura = false;
    bool forza = false;
    QString aliquote;
    QString pagamenti;
    QString utente;
    QString password;
    QString cartella;
    QString controlla;            // scontrino già emesso, come è stampato: "0042-0008"
    QDate controllaData;
    QString xmlLibero;            // richiesta scritta a mano (solo dalla finestra)
};

using Scrivi = std::function<void(const QString&)>;

// Impostazioni della cassa su questo PC (%LOCALAPPDATA%\Mondo del Risparmio\mdr-cassa\mdr-cassa.ini):
// se ci sono, la finestra parte con lo stesso indirizzo, utente, password e codici della cassa.
QString fileImpostazioniCassa()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(QStringLiteral("Mondo del Risparmio/mdr-cassa/mdr-cassa.ini"));
}

QString cartellaPredefinita()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("prova-rt"));
}

RigaCarrello riga(const QString& descrizione, const QString& reparto, int aliquota, const QString& natura,
                  Quantita q, int centesimi, int sconto = 0)
{
    return {QUuid::createUuid(), descrizione, reparto, {aliquota, natura}, q, Money::fromCents(centesimi),
            Money::fromCents(sconto)};
}

void paga(Carrello& c, TipoPagamento tipo)
{
    c.aggiungiPagamento({tipo, c.residuo()});
}

// Una richiesta scritta a mano che emetterebbe un documento fiscale o una chiusura.
bool richiestaFiscale(const QString& xml)
{
    for (const char* tag : {"printerFiscalReceipt", "printerFiscalReport", "printZReport", "beginFiscalReceipt",
                            "beginRtDocRefund", "beginRtDocAnnulment"})
        if (xml.contains(QLatin1String(tag), Qt::CaseInsensitive))
            return true;
    return false;
}

// Reso e annullo cominciano chiedendo al registratore se conosce lo scontrino d'origine (checkOnly:
// non apre e non emette nessun documento). Qui si fa solo quella domanda, su uno scontrino già emesso.
// Si prova anche la chiusura prima e quella dopo: se risponde lì, il programma conta le Z sfasate.
bool controllaScontrino(const OpzioniProva& o, StampanteCustomXml& rt, TrasportoConRegistro& reg, const Scrivi& scrivi)
{
    const auto m = QRegularExpression(QStringLiteral("^\\s*(\\d{1,4})\\s*[-/ ]\\s*(\\d{1,4})\\s*$")).match(o.controlla);
    if (!m.hasMatch() || !o.controllaData.isValid()) {
        scrivi(QStringLiteral("ERRORE  controllo scontrino: scrivere il numero come è stampato, es. 0042-0008, e la data"));
        return false;
    }
    const int z = m.captured(1).toInt();
    const int numero = m.captured(2).toInt();
    int trovatoZ = 0;
    QString risposta;
    for (const int prova : {z, z - 1, z + 1}) {
        if (prova <= 0 || prova > 9999)
            continue;
        reg.nota(QStringLiteral("controllo scontrino %1-%2 del %3 (solo domanda)")
                     .arg(prova, 4, 10, QLatin1Char('0')).arg(numero, 4, 10, QLatin1Char('0'))
                     .arg(o.controllaData.toString(QStringLiteral("dd/MM/yyyy"))));
        const auto r = reg.invia(xmlAnnullo({rt.matricola(), o.controllaData, prova, numero}, rt.matricola(), true), 30000);
        const auto c = r.ricevuta ? leggiRispostaCustom(r.corpo) : RispostaCustom{};
        if (!r.ricevuta || !c.valida || !c.successo) {
            scrivi(QStringLiteral("ERRORE  controllo scontrino: %1")
                       .arg(!r.ricevuta ? r.errore : c.valida ? messaggioErroreCustom(c.stato) : QStringLiteral("risposta non leggibile")));
            return false;
        }
        const QString esito = c.valore(QStringLiteral("responseBuf")).trimmed();
        scrivi(QStringLiteral("        scontrino %1-%2: risposta \"%3\"")
                   .arg(prova, 4, 10, QLatin1Char('0')).arg(numero, 4, 10, QLatin1Char('0')).arg(esito));
        if (!esito.startsWith(QLatin1Char('0'))) {
            trovatoZ = prova;
            risposta = esito;
            break;
        }
    }
    if (const auto s = rt.stato(); s.numeroAzzeramento > 0)
        scrivi(QStringLiteral("        il programma scrive gli scontrini di adesso con la chiusura %1")
                   .arg(s.numeroAzzeramento, 4, 10, QLatin1Char('0')));
    if (!trovatoZ) {
        scrivi(QStringLiteral("ERRORE  controllo scontrino: il registratore non lo trova (numero e data giusti?)"));
        return false;
    }
    if (trovatoZ != z) {
        scrivi(QStringLiteral("ERRORE  controllo scontrino: lo trova con la chiusura %1 invece di %2, il programma va corretto")
                   .arg(trovatoZ).arg(z));
        return false;
    }
    if (!risposta.startsWith(QLatin1Char('1'))) {
        scrivi(QStringLiteral("ERRORE  controllo scontrino: lo conosce ma non lascia annullarlo (già annullato o reso?)"));
        return false;
    }
    scrivi(QStringLiteral("OK      controllo scontrino: il registratore lo conosce e permette l'annullo"));
    return true;
}

// Esegue le prove scelte. Ritorna 0 se tutto è andato, 1 se qualcosa no.
int eseguiProva(const OpzioniProva& o, const Scrivi& scrivi)
{
    int passati = 0;
    int falliti = 0;
    auto esito = [&](const QString& passo, const EsitoFiscale& e) {
        if (e.ok) {
            ++passati;
            QString dettaglio;
            if (e.numeroAzzeramento || e.numeroDocumento)
                dettaglio = QStringLiteral("  (Z %1, documento %2)").arg(e.numeroAzzeramento).arg(e.numeroDocumento);
            scrivi(QStringLiteral("OK      %1%2").arg(passo, dettaglio));
        } else {
            ++falliti;
            scrivi(QStringLiteral("ERRORE  %1: %2").arg(passo, e.errore));
        }
    };

    const QString cartella = o.cartella.isEmpty() ? cartellaPredefinita() : o.cartella;
    const auto conf = ConfigurazioneCustom::daTesto(o.pagamenti, o.aliquote);

    // Stesso registro della cassa: <cartella>/rt-AAAAMMGG.log, con ogni richiesta e risposta
    auto trasporto = std::make_unique<TrasportoConRegistro>(std::make_unique<TrasportoHttpCustom>(o.indirizzo, o.utente, o.password), cartella, 365);
    auto* reg = trasporto.get();
    const QString registro = reg->fileDiOggi();
    reg->nota(QStringLiteral("Prova su %1, pagamenti \"%2\", aliquote \"%3\", autenticazione=%8, non fiscale=%4 "
                             "cassetto=%5 addestramento=%6 chiusura=%7")
                  .arg(o.indirizzo, conf.testoPagamenti(), conf.testoAliquote())
                  .arg(o.nonFiscale)
                  .arg(o.cassetto)
                  .arg(o.addestramento)
                  .arg(o.chiusura)
                  .arg(o.utente.isEmpty() ? QStringLiteral("no") : QStringLiteral("utente ") + o.utente));
    StampanteCustomXml rt(std::move(trasporto), conf);
    scrivi(QStringLiteral("Registratore %1 — registro: %2\n").arg(o.indirizzo, QDir::toNativeSeparators(registro)));

    // 1. Sola lettura
    reg->nota(QStringLiteral("informazioni"));
    QString errore;
    if (!rt.leggiInformazioni(&errore)) {
        scrivi(QStringLiteral("ERRORE  informazioni: %1\nIl registratore non risponde: controllare indirizzo, "
                              "rete e servizio XML.").arg(errore));
        return 1;
    }
    scrivi(QStringLiteral("OK      informazioni: matricola %1 — %2").arg(rt.matricola(), rt.descrizioneInformazioni()));
    scrivi(QStringLiteral("        modalità: %1").arg(rt.inAddestramento() ? QStringLiteral("ADDESTRAMENTO")
                                                                           : QStringLiteral("normale (fiscale)")));
    reg->nota(QStringLiteral("stato"));
    esito(QStringLiteral("stato"), rt.stato());
    reg->nota(QStringLiteral("aliquote"));
    {
        QString errore;
        const auto aliquote = rt.aliquoteProgrammate(&errore);
        if (aliquote.isEmpty()) {
            scrivi(QStringLiteral("ERRORE  aliquote: %1").arg(errore.isEmpty() ? QStringLiteral("non lette") : errore));
        } else {
            scrivi(QStringLiteral("OK      aliquote sul registratore: %1").arg(descriviAliquote(aliquote)));
            // Reparti standard del negozio: 1 = 22%, 2 = 10%, 3 = 4%, 4 = esente, 5 = 5%
            const QList<QPair<int, AliquotaIva>> reparti{{1, {2200, {}}}, {2, {1000, {}}}, {3, {400, {}}},
                                                         {4, {0, QStringLiteral("N4")}}, {5, {500, {}}}};
            for (const auto& a : controllaAliquote(aliquote, reparti, conf))
                scrivi(QStringLiteral("ATTENZIONE IVA: %1").arg(a));
            // Aliquote a 0%: natura di esenzione impostata sul registratore (getVatRate)
            const auto esenzioni = rt.righeIva(codiciAZero(aliquote, conf));
            for (const auto& e : esenzioni)
                scrivi(QStringLiteral("        %1").arg(descriviEsenzione(e)));
            for (const auto& a : controllaEsenzioni(esenzioni))
                scrivi(QStringLiteral("ATTENZIONE IVA: %1").arg(a));
        }
    }

    // 2. Prove senza documenti fiscali
    if (!o.controlla.trimmed().isEmpty())
        controllaScontrino(o, rt, *reg, scrivi) ? ++passati : ++falliti;
    if (o.nonFiscale) {
        reg->nota(QStringLiteral("stampa non fiscale"));
        esito(QStringLiteral("stampa non fiscale"),
              rt.stampaNonFiscale({QStringLiteral("MONDO DEL RISPARMIO"), QStringLiteral("PROVA DI STAMPA"),
                                   QDateTime::currentDateTime().toString(QStringLiteral("dd/MM/yyyy HH:mm:ss")),
                                   QStringLiteral("NESSUN VALORE FISCALE")}));
    }
    if (o.cassetto) {
        reg->nota(QStringLiteral("cassetto"));
        esito(QStringLiteral("apertura cassetto"), rt.aperturaCassetto());
    }
    if (!o.xmlLibero.trimmed().isEmpty()) {
        if (richiestaFiscale(o.xmlLibero) && !(o.addestramento && (rt.inAddestramento() || o.forza))) {
            ++falliti;
            scrivi(QStringLiteral("FERMO   richiesta a mano: contiene un documento fiscale o una chiusura. "
                                  "Si manda solo in addestramento (spuntare le vendite di prova)."));
        } else {
            reg->nota(QStringLiteral("richiesta scritta a mano"));
            const auto r = reg->invia(o.xmlLibero.trimmed().toUtf8(), 30000);
            if (!r.ricevuta) {
                ++falliti;
                scrivi(QStringLiteral("ERRORE  richiesta a mano: %1").arg(r.errore));
            } else {
                const auto c = leggiRispostaCustom(r.corpo);
                const bool ok = c.valida && c.successo;
                ok ? ++passati : ++falliti;
                scrivi(QStringLiteral("%1 richiesta a mano%2\n%3")
                           .arg(ok ? QStringLiteral("OK     ") : QStringLiteral("ERRORE "),
                                c.valida && !c.successo ? QStringLiteral(": ") + messaggioErroreCustom(c.stato) : QString(),
                                QString::fromUtf8(r.corpo).trimmed()));
            }
        }
    }

    if (!o.addestramento) {
        scrivi(QStringLiteral("\nNessun documento fiscale emesso. Le vendite di prova si fanno solo con il "
                              "registratore in MODALITÀ ADDESTRAMENTO."));
        scrivi(QStringLiteral("Riepilogo: %1 passi riusciti, %2 con errore. Registro: %3")
                   .arg(passati).arg(falliti).arg(QDir::toNativeSeparators(registro)));
        return falliti ? 1 : 0;
    }
    // Sicurezza in più: getInfo dice se il registratore è in simulazione (addestramento). Se non lo
    // è ci si ferma: i documenti sarebbero fiscali veri. --forza solo se si è certi che
    // l'addestramento è attivo e il registratore non lo dice in getInfo.
    if (!rt.inAddestramento() && !o.forza) {
        scrivi(QStringLiteral("\nFERMO: il registratore non risulta in addestramento (getInfo, \"simulation\").\n"
                              "Nessun documento emesso. Un registratore già in servizio non ci può andare: usare le "
                              "prove senza scontrini."));
        return 1;
    }

    // 3. Vendita in contanti, una riga al 22%
    reg->nota(QStringLiteral("vendita contanti"));
    Carrello v1;
    v1.aggiungiRiga(riga(QStringLiteral("PROVA CONTANTI 22%"), QStringLiteral("1"), 2200, {}, Quantita::pezzi(1), 100));
    paga(v1, TipoPagamento::Contanti);
    esito(QStringLiteral("vendita in contanti (1,00 al 22%)"), rt.emettiDocumentoCommerciale(v1));

    // 4. Carta: più pezzi dello stesso articolo al 10%
    reg->nota(QStringLiteral("vendita carta, 3 pezzi"));
    Carrello v2;
    v2.aggiungiRiga(riga(QStringLiteral("PROVA 3 PEZZI 10%"), QStringLiteral("2"), 1000, {}, Quantita::pezzi(3), 120));
    paga(v2, TipoPagamento::Carta);
    const auto e2 = rt.emettiDocumentoCommerciale(v2);
    esito(QStringLiteral("vendita con carta (3 x 1,20 al 10%)"), e2);

    // 5. Aliquote diverse, peso, sconto di riga e sul totale, pagamento misto
    reg->nota(QStringLiteral("vendita aliquote miste, sconti, pagamento misto"));
    Carrello v3;
    v3.aggiungiRiga(riga(QStringLiteral("PROVA 22%"), QStringLiteral("1"), 2200, {}, Quantita::pezzi(1), 250, 20));
    v3.aggiungiRiga(riga(QStringLiteral("PROVA 10%"), QStringLiteral("2"), 1000, {}, Quantita::pezzi(2), 99));
    v3.aggiungiRiga(riga(QStringLiteral("PROVA 4% A PESO"), QStringLiteral("3"), 400, {}, Quantita::fromMillesimi(350), 200));
    v3.aggiungiRiga(riga(QStringLiteral("PROVA ESENTE"), QStringLiteral("4"), 0, QStringLiteral("N4"), Quantita::pezzi(1), 150));
    v3.aggiungiRiga(riga(QStringLiteral("PROVA 5%"), QStringLiteral("5"), 500, {}, Quantita::pezzi(1), 300));
    v3.scontoTotale(Money::fromCents(50));
    v3.aggiungiPagamento({TipoPagamento::Contanti, Money::fromCents(500)});
    paga(v3, TipoPagamento::Carta);
    const auto e3 = rt.emettiDocumentoCommerciale(v3);
    esito(QStringLiteral("vendita con 5 aliquote, sconti e pagamento misto (totale %1)").arg(v3.totale().toString()), e3);

    // 6. Codice fiscale del cliente (spesa sanitaria)
    reg->nota(QStringLiteral("vendita con codice fiscale"));
    Carrello v4;
    v4.aggiungiRiga(riga(QStringLiteral("PROVA DISPOSITIVO MEDICO"), QStringLiteral("1"), 2200, {}, Quantita::pezzi(1), 500));
    v4.impostaCodiceFiscale(QStringLiteral("RSSMRA80A01H501U"));
    paga(v4, TipoPagamento::Bancomat);
    esito(QStringLiteral("vendita con codice fiscale, bancomat"), rt.emettiDocumentoCommerciale(v4));

    // 7. Reso di una riga della vendita con aliquote miste e annullo della vendita con carta
    if (e3.ok) {
        reg->nota(QStringLiteral("reso"));
        Carrello reso;
        reso.aggiungiRiga(v3.righe()[1]);   // i 2 pezzi al 10%
        paga(reso, TipoPagamento::Contanti);
        esito(QStringLiteral("reso di una riga della vendita con aliquote miste"),
              rt.reso(reso, {rt.matricola(), QDate::currentDate(), e3.numeroAzzeramento, e3.numeroDocumento}));
    }
    if (e2.ok) {
        reg->nota(QStringLiteral("annullo"));
        const RiferimentoDocumento rif{rt.matricola(), QDate::currentDate(), e2.numeroAzzeramento, e2.numeroDocumento};
        esito(QStringLiteral("annullo della vendita con carta"), rt.annullo(rif));
        reg->nota(QStringLiteral("annullo ripetuto (deve essere rifiutato)"));
        const auto doppio = rt.annullo(rif);
        scrivi(doppio.ok ? QStringLiteral("ATTENZIONE annullo ripetuto accettato")
                         : QStringLiteral("OK      annullo ripetuto rifiutato: ") + doppio.errore);
    }

    // 8. Ristampa e cassetto
    reg->nota(QStringLiteral("ristampa"));
    esito(QStringLiteral("ristampa dell'ultimo documento"), rt.ristampaUltimoDocumento());
    if (!o.cassetto) {
        reg->nota(QStringLiteral("cassetto"));
        esito(QStringLiteral("apertura cassetto"), rt.aperturaCassetto());
    }

    // 9. Chiusura Z (solo se richiesta)
    if (o.chiusura) {
        reg->nota(QStringLiteral("chiusura Z"));
        const auto z = rt.chiusuraGiornaliera();
        esito(QStringLiteral("chiusura Z"), z);
        if (z.ok && z.totali.presenti) {
            scrivi(QStringLiteral("        totali: corrispettivi %1, vendite %2, resi %3, annulli %4, documenti %5")
                       .arg(z.totali.totale.toString(), z.totali.vendite.toString(), z.totali.resi.toString(),
                            z.totali.annulli.toString())
                       .arg(z.totali.documenti));
            for (auto it = z.totali.perAliquota.cbegin(); it != z.totali.perAliquota.cend(); ++it)
                scrivi(QStringLiteral("        aliquota %1%: %2").arg(it.key() / 100.0).arg(it.value().toString()));
        }
    } else {
        scrivi(QStringLiteral("        chiusura Z non fatta"));
    }

    scrivi(QStringLiteral("\nRiepilogo: %1 passi riusciti, %2 con errore. Registro: %3")
               .arg(passati).arg(falliti).arg(QDir::toNativeSeparators(registro)));
    return falliti ? 1 : 0;
}

// --- Riga di comando ---------------------------------------------------------------------------

int rigaDiComando(const QStringList& a)
{
    QTextStream out(stdout);
    if (a.size() < 2 || a[1].startsWith(QLatin1String("--"))) {
        out << "Uso: mdr-prova-rt <[https://]indirizzo[:porta]> [--non-fiscale] [--cassetto] [--controlla 0042-0008 --data gg/mm/aaaa] "
               "[--addestramento] [--chiusura] "
               "[--aliquote ...] [--pagamenti ...] [--utente u --password p] [--cartella dir] [--forza]\n"
               "Senza argomenti si apre la finestra.\n";
        return 2;
    }
    auto opzione = [&a](const QString& nome) {
        const int i = a.indexOf(nome);
        return i > 0 && i + 1 < a.size() ? a[i + 1] : QString();
    };
    OpzioniProva o;
    o.indirizzo = a[1];
    o.nonFiscale = a.contains(QStringLiteral("--non-fiscale"));
    o.controlla = opzione(QStringLiteral("--controlla"));
    o.controllaData = QDate::fromString(opzione(QStringLiteral("--data")), QStringLiteral("dd/MM/yyyy"));
    o.cassetto = a.contains(QStringLiteral("--cassetto"));
    o.addestramento = a.contains(QStringLiteral("--addestramento"));
    o.chiusura = a.contains(QStringLiteral("--chiusura"));
    o.forza = a.contains(QStringLiteral("--forza"));
    o.aliquote = opzione(QStringLiteral("--aliquote"));
    o.pagamenti = opzione(QStringLiteral("--pagamenti"));
    o.cartella = opzione(QStringLiteral("--cartella"));
    o.utente = opzione(QStringLiteral("--utente"));
    o.password = opzione(QStringLiteral("--password"));
    return eseguiProva(o, [&out](const QString& riga) {
        out << riga << "\n";
        out.flush();
    });
}

// --- Finestra ----------------------------------------------------------------------------------

class FinestraProva : public QDialog {
public:
    FinestraProva()
    {
        setWindowTitle(QStringLiteral("Mondo del Risparmio — Prova del registratore"));
        resize(940, 650);   // ci sta anche sul POS a 1024x768, con barra del titolo e di Windows
        QSettings s(QStringLiteral("Mondo del Risparmio"), QStringLiteral("mdr-prova-rt"));

        auto* titolo = new QLabel(QStringLiteral(
            "<b>Prova del registratore Custom</b><br>Ogni scambio col registratore viene scritto nel registro "
            "(da mandare a chi segue il programma)."));
        titolo->setWordWrap(true);

        // Valori della cassa di questo PC, se c'è: si usano dove la prova non ne ha di suoi.
        const bool cassa = QFileInfo::exists(fileImpostazioniCassa());
        QSettings c(fileImpostazioniCassa(), QSettings::IniFormat);
        auto valore = [&](const QString& chiaveProva, const QString& chiaveCassa) {
            const QString v = s.value(chiaveProva).toString();
            return v.isEmpty() && cassa ? c.value(chiaveCassa).toString() : v;
        };

        m_indirizzo = new QLineEdit(valore(QStringLiteral("indirizzo"), QStringLiteral("rt/indirizzo")));
        m_indirizzo->setPlaceholderText(QStringLiteral("es. 192.168.1.50 oppure https://192.168.1.50"));
        m_utente = new QLineEdit(valore(QStringLiteral("utente"), QStringLiteral("rt/utente")));
        m_utente->setPlaceholderText(QStringLiteral("se il registratore lo chiede: di solito la matricola"));
        m_password = new QLineEdit(cassa ? c.value(QStringLiteral("rt/password")).toString() : QString());
        m_password->setEchoMode(QLineEdit::Password);
        m_password->setPlaceholderText(QStringLiteral("se il registratore la chiede: di solito la matricola"));
        auto* formIndirizzo = new QFormLayout;
        formIndirizzo->addRow(QStringLiteral("Indirizzo IP del registratore:"), m_indirizzo);
        formIndirizzo->addRow(QStringLiteral("Utente:"), m_utente);
        formIndirizzo->addRow(QStringLiteral("Password:"), m_password);
        if (cassa) {
            auto* daCassa = new QLabel(QStringLiteral("Valori vuoti presi dalle impostazioni della cassa di questo PC."));
            daCassa->setStyleSheet(QStringLiteral("color:gray;"));
            formIndirizzo->addRow(QString(), daCassa);
        }

        // Prove sicure
        auto* sicure = new QGroupBox(QStringLiteral("Prove senza scontrini (si possono fare col registratore in servizio)"));
        auto* letture = new QCheckBox(QStringLiteral("Letture: informazioni, stato, modalità (sempre)"));
        letture->setChecked(true);
        letture->setEnabled(false);
        m_nonFiscale = new QCheckBox(QStringLiteral("Stampa non fiscale di prova (4 righe, nessun valore fiscale)"));
        m_nonFiscale->setChecked(true);
        m_cassetto = new QCheckBox(QStringLiteral("Apertura del cassetto"));
        auto* ls = new QVBoxLayout(sicure);
        ls->addWidget(letture);
        ls->addWidget(m_nonFiscale);
        ls->addWidget(m_cassetto);
        auto* perReso = new QLabel(QStringLiteral(
            "<b>Reso e annullo</b>: scrivere uno scontrino già fatto da questo registratore. Si chiede solo se lo "
            "conosce: non si annulla e non si stampa niente. Vuoto = non si controlla."));
        perReso->setWordWrap(true);
        ls->addWidget(perReso);
        m_controlla = new QLineEdit;
        m_controlla->setObjectName("controlla_numero");
        m_controlla->setPlaceholderText(QStringLiteral("numero stampato, es. 0042-0008"));
        m_controllaData = new QDateEdit(QDate::currentDate());
        m_controllaData->setCalendarPopup(true);
        m_controllaData->setDisplayFormat(QStringLiteral("dd/MM/yyyy"));
        auto* rigaControllo = new QHBoxLayout;
        rigaControllo->addWidget(m_controlla, 1);
        rigaControllo->addWidget(new QLabel(QStringLiteral("del")));
        rigaControllo->addWidget(m_controllaData);
        ls->addLayout(rigaControllo);

        // Documenti fiscali
        auto* fiscali = new QGroupBox(QStringLiteral("Documenti fiscali di prova (SOLO con un registratore in addestramento, mai in servizio)"));
        m_addestramento = new QCheckBox(QStringLiteral("4 vendite, un reso, un annullo, ristampa"));
        m_chiusura = new QCheckBox(QStringLiteral("Chiusura Z alla fine"));
        m_forza = new QCheckBox(QStringLiteral("Forza: è in addestramento anche se il registratore non lo dice"));
        m_chiusura->setEnabled(false);
        m_forza->setEnabled(false);
        auto* avviso = new QLabel(QStringLiteral(
            "Se il registratore non risulta in addestramento il programma si ferma da solo e non emette niente."));
        avviso->setWordWrap(true);
        avviso->setStyleSheet(QStringLiteral("color:#a33;"));
        auto* lf = new QVBoxLayout(fiscali);
        lf->addWidget(m_addestramento);
        lf->addWidget(m_chiusura);
        lf->addWidget(m_forza);
        lf->addWidget(avviso);
        connect(m_addestramento, &QCheckBox::toggled, this, [this](bool on) {
            m_chiusura->setEnabled(on);
            m_forza->setEnabled(on);
            if (!on) {
                m_chiusura->setChecked(false);
                m_forza->setChecked(false);
            }
        });

        // Avanzate (nascoste)
        auto* mostraAvanzate = new QToolButton;
        mostraAvanzate->setText(QStringLiteral("Avanzate ▸"));
        mostraAvanzate->setCheckable(true);
        mostraAvanzate->setAutoRaise(true);
        auto* avanzate = new QGroupBox(QStringLiteral("Avanzate"));
        avanzate->setVisible(false);
        m_aliquote = new QLineEdit(valore(QStringLiteral("aliquote"), QStringLiteral("rt/aliquote")));
        m_aliquote->setPlaceholderText(QStringLiteral("es. 2200=1;1000=2;400=3;N4=4;500=5 (vuoto = IVA dal reparto)"));
        m_pagamenti = new QLineEdit(valore(QStringLiteral("pagamenti"), QStringLiteral("rt/pagamenti")));
        m_pagamenti->setPlaceholderText(QStringLiteral("vuoto = contanti 1, carte 3, Satispay 8, buoni 5, non riscosso 6"));
        m_cartella = new QLineEdit(s.value(QStringLiteral("cartella"), cartellaPredefinita()).toString());
        m_xml = new QPlainTextEdit;
        m_xml->setPlaceholderText(QStringLiteral(
            "Richiesta XML scritta a mano (facoltativa), es.\n"
            "<printerCommand><queryPrinterStatus></queryPrinterStatus></printerCommand>\n"
            "Documenti fiscali e chiusure qui si mandano solo in addestramento."));
        m_xml->setMaximumHeight(90);
        auto* la = new QFormLayout(avanzate);
        la->addRow(QStringLiteral("Aliquote (IVA=idVat):"), m_aliquote);
        la->addRow(QStringLiteral("Pagamenti:"), m_pagamenti);
        la->addRow(QStringLiteral("Cartella del registro:"), m_cartella);
        la->addRow(QStringLiteral("Richiesta XML:"), m_xml);
        fiscali->setVisible(false);
        connect(mostraAvanzate, &QToolButton::toggled, this, [avanzate, fiscali, mostraAvanzate](bool on) {
            avanzate->setVisible(on);
            fiscali->setVisible(on);
            mostraAvanzate->setText(on ? QStringLiteral("Avanzate ▾") : QStringLiteral("Avanzate ▸"));
        });

        // Registro a video
        m_log = new QPlainTextEdit;
        m_log->setReadOnly(true);
        m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_log->setPlaceholderText(QStringLiteral("Qui compare l'esito di ogni passo."));

        m_avvia = new QPushButton(QStringLiteral("Avvia prova"));
        m_avvia->setDefault(true);
        auto* apri = new QPushButton(QStringLiteral("Apri cartella del registro"));
        auto* chiudi = new QPushButton(QStringLiteral("Chiudi"));
        connect(m_avvia, &QPushButton::clicked, this, [this] { avvia(); });
        connect(apri, &QPushButton::clicked, this, [this] {
            QDir().mkpath(m_cartella->text());
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_cartella->text()));
        });
        connect(chiudi, &QPushButton::clicked, this, &QDialog::reject);
        auto* pulsanti = new QHBoxLayout;
        pulsanti->addWidget(m_avvia);
        pulsanti->addWidget(apri);
        pulsanti->addStretch();
        pulsanti->addWidget(chiudi);

        auto* l = new QVBoxLayout(this);
        l->addWidget(titolo);
        l->addLayout(formIndirizzo);
        auto* gruppi = new QHBoxLayout;
        gruppi->addWidget(sicure, 1);
        l->addLayout(gruppi);
        l->addWidget(mostraAvanzate, 0, Qt::AlignLeft);
        l->addWidget(fiscali);
        l->addWidget(avanzate);
        l->addWidget(m_log, 1);
        l->addLayout(pulsanti);
    }

    void reject() override
    {
        if (m_lavoro)   // una prova in corso non si interrompe a metà
            return;
        QDialog::reject();
    }

private:
    void avvia()
    {
        OpzioniProva o;
        o.indirizzo = m_indirizzo->text().trimmed();
        if (o.indirizzo.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Scrivere l'indirizzo IP del registratore."));
            m_indirizzo->setFocus();
            return;
        }
        o.nonFiscale = m_nonFiscale->isChecked();
        o.cassetto = m_cassetto->isChecked();
        o.controlla = m_controlla->text().trimmed();
        o.controllaData = m_controllaData->date();
        o.addestramento = m_addestramento->isChecked();
        o.chiusura = m_chiusura->isChecked();
        o.forza = m_forza->isChecked();
        o.aliquote = m_aliquote->text().trimmed();
        o.pagamenti = m_pagamenti->text().trimmed();
        o.utente = m_utente->text().trimmed();
        o.password = m_password->text();
        o.cartella = m_cartella->text().trimmed();
        o.xmlLibero = m_xml->toPlainText();

        if (o.addestramento) {
            const QString testo = QStringLiteral(
                "Verranno emessi documenti di prova%1.\n\nVa fatto SOLO con il registratore in MODALITÀ ADDESTRAMENTO%2.\n\n"
                "Continuare?")
                                      .arg(o.chiusura ? QStringLiteral(" e la chiusura Z") : QString(),
                                           o.forza ? QStringLiteral(": con \"Forza\" il controllo automatico è "
                                                                    "disattivato, i documenti sarebbero fiscali veri "
                                                                    "se non lo fosse")
                                                   : QString());
            if (QMessageBox::warning(this, windowTitle(), testo, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                != QMessageBox::Yes)
                return;
        }

        QSettings s(QStringLiteral("Mondo del Risparmio"), QStringLiteral("mdr-prova-rt"));
        s.setValue(QStringLiteral("indirizzo"), o.indirizzo);
        s.setValue(QStringLiteral("aliquote"), o.aliquote);
        s.setValue(QStringLiteral("pagamenti"), o.pagamenti);
        s.setValue(QStringLiteral("utente"), o.utente);
        s.setValue(QStringLiteral("cartella"), o.cartella);

        m_log->clear();
        m_avvia->setEnabled(false);
        m_avvia->setText(QStringLiteral("Prova in corso..."));
        QPointer<QPlainTextEdit> log = m_log;
        auto scrivi = [log](const QString& riga) {
            QMetaObject::invokeMethod(
                log, [log, riga] { if (log) log->appendPlainText(riga); }, Qt::QueuedConnection);
        };
        m_lavoro = QThread::create([o, scrivi] { eseguiProva(o, scrivi); });
        connect(m_lavoro, &QThread::finished, this, [this] {
            m_lavoro->deleteLater();
            m_lavoro = nullptr;
            m_avvia->setEnabled(true);
            m_avvia->setText(QStringLiteral("Avvia prova"));
        });
        m_lavoro->start();
    }

    QLineEdit* m_indirizzo = nullptr;
    QCheckBox* m_nonFiscale = nullptr;
    QCheckBox* m_cassetto = nullptr;
    QLineEdit* m_controlla = nullptr;
    QDateEdit* m_controllaData = nullptr;
    QCheckBox* m_addestramento = nullptr;
    QCheckBox* m_chiusura = nullptr;
    QCheckBox* m_forza = nullptr;
    QLineEdit* m_aliquote = nullptr;
    QLineEdit* m_pagamenti = nullptr;
    QLineEdit* m_utente = nullptr;
    QLineEdit* m_password = nullptr;
    QLineEdit* m_cartella = nullptr;
    QPlainTextEdit* m_xml = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_avvia = nullptr;
    QThread* m_lavoro = nullptr;
};

} // namespace

int main(int argc, char* argv[])
{
    if (argc > 1) {
#ifdef Q_OS_WIN
        // Programma a finestre: da riga di comando si riaggancia alla console di chi lo ha lanciato.
        // Se l'uscita va già in un file (> prova.txt) si lascia lì.
        if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
            std::freopen("CONOUT$", "w", stdout);
            std::freopen("CONOUT$", "w", stderr);
            SetConsoleOutputCP(CP_UTF8);
        }
#endif
        QCoreApplication app(argc, argv);
        return rigaDiComando(app.arguments());
    }
    QApplication app(argc, argv);
    FinestraProva f;
    f.show();
    return app.exec();
}
