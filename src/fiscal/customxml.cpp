#include "customxml.h"

#include <QDate>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTime>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#if QT_CONFIG(ssl)
#include <QSslError>
#endif
#include <QThread>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <utility>

namespace mdr {

namespace {

constexpr int kAttesaComando = 10000;
constexpr int kAttesaDocumento = 60000;
constexpr int kAttesaChiusura = 180000;
constexpr int kLettureDopoRispostaPersa = 3;
constexpr int kDescrizione = 22;   // caratteri della descrizione di una riga sul registratore
constexpr int kMessaggio = 42;

using Attributi = QList<QPair<QString, QString>>;

// Il registratore stampa in ASCII: niente accenti né simboli fuori tabella.
QString testoStampabile(const QString& testo, int massimo)
{
    const QString scomposto = testo.normalized(QString::NormalizationForm_KD);
    QString out;
    for (const QChar c : scomposto) {
        if (c == QChar(0x20AC))
            out += QStringLiteral("EUR");
        else if (c.unicode() >= 32 && c.unicode() < 127)
            out += c;
    }
    return out.simplified().left(massimo);
}

// Importi del registratore: "000000900" in centesimi oppure "9.00" in euro.
Money importoCustom(const QString& testo)
{
    const QString t = testo.trimmed();
    const int punto = t.indexOf(QLatin1Char('.'));
    if (punto < 0)
        return Money::fromCents(t.toLongLong());
    const bool negativo = t.startsWith(QLatin1Char('-'));
    const qint64 euro = t.left(punto).remove(QLatin1Char('-')).toLongLong();
    const qint64 cent = (t.mid(punto + 1) + QStringLiteral("00")).left(2).toLongLong();
    const qint64 totale = euro * 100 + cent;
    return Money::fromCents(negativo ? -totale : totale);
}

// Aliquote: "2200" (2 interi e 2 decimali) oppure "22.00".
int aliquotaCustom(const QString& testo)
{
    const QString t = testo.trimmed();
    if (t.contains(QLatin1Char('.')))
        return static_cast<int>(importoCustom(t).cents());
    return t.toInt();
}

QString chiaveAliquota(const AliquotaIva& iva)
{
    return iva.natura.isEmpty() ? QString::number(iva.basisPoints) : iva.natura.toUpper();
}

QString numero4(int n)
{
    return QStringLiteral("%1").arg(n, 4, 10, QLatin1Char('0'));
}

class ScrittoreXml {
public:
    explicit ScrittoreXml(const QString& radice)
        : m_xml(&m_dati)
    {
        m_xml.setAutoFormatting(true);
        m_xml.writeStartDocument();
        m_xml.writeStartElement(radice);
    }

    // Ogni comando come <tag ...></tag>, la forma degli esempi Custom.
    void comando(const QString& tag, const Attributi& attributi = {})
    {
        m_xml.writeStartElement(tag);
        for (const auto& [nome, valore] : attributi)
            m_xml.writeAttribute(nome, valore);
        m_xml.writeCharacters(QString());
        m_xml.writeEndElement();
    }

    QByteArray fine()
    {
        m_xml.writeEndElement();
        m_xml.writeEndDocument();
        return m_dati;
    }

private:
    QByteArray m_dati;
    QXmlStreamWriter m_xml;
};

void scriviRighe(ScrittoreXml& xml, const Carrello& carrello, const ConfigurazioneCustom& conf)
{
    for (const auto& r : carrello.righe()) {
        Attributi base{{QStringLiteral("description"), testoStampabile(r.descrizione, kDescrizione)}};
        Attributi dove;
        if (r.reparto.toInt() > 0)
            dove << qMakePair(QStringLiteral("department"), r.reparto);
        const auto idVat = conf.aliquote.constFind(chiaveAliquota(r.iva));
        if (idVat != conf.aliquote.cend())
            dove << qMakePair(QStringLiteral("idVat"), QString::number(*idVat));

        const bool unPezzo = r.quantita == Quantita::pezzi(1);
        const bool pezziInteri = r.quantita.millesimi() % 1000 == 0;
        Attributi riga = base;
        // La quantità richiede idVat; senza, o a peso, si stampa il prezzo della riga con una
        // riga descrittiva "0,350 x 2,00".
        if (!unPezzo && pezziInteri && idVat != conf.aliquote.cend()) {
            riga << qMakePair(QStringLiteral("unitPrice"), QString::number(r.prezzoUnitario.cents()));
            riga += dove;
            riga << qMakePair(QStringLiteral("quantity"), QString::number(r.quantita.millesimi() / 1000));
        } else {
            if (!unPezzo) {
                xml.comando(QStringLiteral("printRecMessage"),
                            {{QStringLiteral("messageType"), QStringLiteral("1")},
                             {QStringLiteral("font"), QStringLiteral("1")},
                             {QStringLiteral("message"),
                              testoStampabile(QStringLiteral("%1 x %2").arg(r.quantita.toString(),
                                                                            r.prezzoUnitario.toString()),
                                              kMessaggio)}});
            }
            riga << qMakePair(QStringLiteral("unitPrice"), QString::number((r.prezzoUnitario * r.quantita).cents()));
            riga += dove;
        }
        xml.comando(QStringLiteral("printRecItem"), riga);

        if (r.sconto > Money()) {
            // Solo promozione: sullo scontrino il suo nome ("3x2 COLAZIONE (3X2)"); altrimenti SCONTO
            const QString descrizione = r.scontoPromo == r.sconto && !r.promozione.isEmpty()
                                            ? testoStampabile(r.promozione.toUpper(), kDescrizione)
                                            : QStringLiteral("SCONTO");
            Attributi sconto{{QStringLiteral("adjustmentType"), QStringLiteral("3")},
                             {QStringLiteral("description"), descrizione},
                             {QStringLiteral("amount"), QString::number(r.sconto.cents())}};
            sconto += dove;
            xml.comando(QStringLiteral("printRecItemAdjustment"), sconto);
        }
    }
}

void scriviPagamento(ScrittoreXml& xml, TipoPagamento tipo, Money importo, const ConfigurazioneCustom& conf)
{
    // Manuale Web Services pag. 99: paymentType 1-30 = pagamento programmato sul registratore.
    xml.comando(QStringLiteral("printRecTotal"),
                {{QStringLiteral("description"), testoStampabile(nomePagamento(tipo).toUpper(), kDescrizione)},
                 {QStringLiteral("payment"), QString::number(importo.cents())},
                 {QStringLiteral("paymentType"), QString::number(conf.pagamenti.value(tipo, 1))}});
}

// Codice a barre EAN-13. Modi in ordine di probabilità, da confermare sul registratore vero.
void scriviBarcode(ScrittoreXml& xml, int modo, const QString& codice)
{
    Attributi a;
    if (modo == 1)
        a = {{QStringLiteral("hRIPosition"), QStringLiteral("1")}, {QStringLiteral("codeType"), QStringLiteral("3")},
             {QStringLiteral("barCodeHeight"), QStringLiteral("9")}};
    else if (modo == 2)
        a = {{QStringLiteral("position"), QStringLiteral("901")}, {QStringLiteral("width"), QStringLiteral("2")},
             {QStringLiteral("height"), QStringLiteral("66")}, {QStringLiteral("hRIPosition"), QStringLiteral("2")},
             {QStringLiteral("hRIFont"), QStringLiteral("A")}, {QStringLiteral("codeType"), QStringLiteral("EAN13")}};
    else
        a = {{QStringLiteral("hRIPosition"), QStringLiteral("1")}, {QStringLiteral("codeType"), QStringLiteral("2")},
             {QStringLiteral("barCodeHeight"), QStringLiteral("9")}};
    a << qMakePair(QStringLiteral("code"), codice);
    xml.comando(QStringLiteral("printBarCode"), a);
}

// Rifiuti che non dipendono da cosa c'è scritto nello scontrino (carta, Z da fare, occupato...):
// rifarlo senza codice a barre non servirebbe.
bool rifiutoDelRegistratore(int stato)
{
    static const QSet<int> altri{9, 10, 16, 18, 21, 30, 33, 37, 47, 48, 54, 57, 61, 64, 67, 70, 73, 75, 76, 82, 84};
    return altri.contains(stato);
}

Attributi riferimento(const RiferimentoDocumento& rif, const QString& matricolaPropria, bool soloVerifica)
{
    Attributi a{{QStringLiteral("docRefZ"), numero4(rif.numeroAzzeramento)},
                {QStringLiteral("docRefNumber"), numero4(rif.numeroDocumento)},
                {QStringLiteral("docDate"), rif.data.toString(QStringLiteral("ddMMyy"))}};
    // Documento di un altro registratore: si indica la sua matricola.
    if (!rif.matricolaRt.isEmpty() && rif.matricolaRt.compare(matricolaPropria, Qt::CaseInsensitive) != 0)
        a << qMakePair(QStringLiteral("fiscalSerial"), rif.matricolaRt);
    if (soloVerifica)
        a << qMakePair(QStringLiteral("checkOnly"), QStringLiteral("1"));
    return a;
}

QString controllaRighe(const Carrello& carrello, const ConfigurazioneCustom& conf)
{
    for (const auto& r : carrello.righe()) {
        if (r.reparto.toInt() <= 0 && !conf.aliquote.contains(chiaveAliquota(r.iva)))
            return QStringLiteral("La riga \"%1\" non ha un reparto e l'aliquota %2 non è associata a un'IVA del "
                                  "registratore (Impostazioni > Registratore).")
                .arg(r.descrizione, chiaveAliquota(r.iva));
        if (r.quantita <= Quantita() || r.prezzoUnitario < Money())
            return QStringLiteral("La riga \"%1\" ha quantità o prezzo non validi.").arg(r.descrizione);
    }
    return {};
}

} // namespace

// --- Registro degli scambi -----------------------------------------------------------------------

TrasportoConRegistro::TrasportoConRegistro(std::unique_ptr<TrasportoRt> vero, QString cartella, int giorni)
    : m_vero(std::move(vero))
    , m_cartella(std::move(cartella))
{
    QDir dir(m_cartella);
    dir.mkpath(QStringLiteral("."));
    const QDate limite = QDate::currentDate().addDays(-giorni);
    for (const auto& f : dir.entryInfoList({QStringLiteral("rt-*.log")}, QDir::Files)) {
        const QDate data = QDate::fromString(f.completeBaseName().mid(3), QStringLiteral("yyyyMMdd"));
        if (data.isValid() && data < limite)
            QFile::remove(f.absoluteFilePath());
    }
}

QString TrasportoConRegistro::fileDiOggi() const
{
    return QDir(m_cartella).filePath(QStringLiteral("rt-%1.log").arg(QDate::currentDate().toString(QStringLiteral("yyyyMMdd"))));
}

void TrasportoConRegistro::scrivi(const QByteArray& testo)
{
    QFile f(fileDiOggi());
    if (f.open(QIODevice::WriteOnly | QIODevice::Append))
        f.write(testo);
}

void TrasportoConRegistro::nota(const QString& testo)
{
    scrivi(QStringLiteral("\n==== %1  %2\n").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz")), testo).toUtf8());
}

RispostaTrasporto TrasportoConRegistro::invia(const QByteArray& xml, int attesaMs)
{
    scrivi(QStringLiteral("\n---- richiesta %1\n").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz"))).toUtf8() + xml);
    const auto r = m_vero->invia(xml, attesaMs);
    scrivi(QStringLiteral("\n---- risposta %1%2\n")
               .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz")),
                    r.ricevuta ? QString() : QStringLiteral(" NON RICEVUTA (%1%2)").arg(r.errore,
                                                  r.forseEseguita ? QStringLiteral(", forse eseguita") : QString()))
               .toUtf8()
           + r.corpo + "\n");
    return r;
}

// --- Trasporto HTTP ----------------------------------------------------------------------------

TrasportoHttpCustom::TrasportoHttpCustom(const QString& indirizzo, const QString& utente, const QString& password)
    : m_rete(std::make_unique<QNetworkAccessManager>())
{
    impostaAccesso(utente, password);
    QString base = indirizzo.trimmed();
    if (!base.startsWith(QStringLiteral("http://")) && !base.startsWith(QStringLiteral("https://")))
        base.prepend(QStringLiteral("http://"));
    m_url = QUrl(base);
    m_url.setPath(QStringLiteral("/xml/printer.htm"));
    // Il registratore è nella rete del negozio: mai passare da un proxy di sistema.
    m_rete->setProxy(QNetworkProxy::NoProxy);
}

void TrasportoHttpCustom::impostaAccesso(const QString& utente, const QString& password)
{
    m_autorizzazione.clear();
    if (!utente.isEmpty() || !password.isEmpty())
        m_autorizzazione = QByteArrayLiteral("Basic ") + (utente + QLatin1Char(':') + password).toUtf8().toBase64();
}

TrasportoHttpCustom::~TrasportoHttpCustom() = default;

RispostaTrasporto TrasportoHttpCustom::invia(const QByteArray& xml, int attesaMs)
{
    RispostaTrasporto esito;
    QNetworkRequest richiesta(m_url);
    richiesta.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("text/xml; charset=utf-8"));
    richiesta.setTransferTimeout(attesaMs);
    // Si manda subito (non solo dopo un 401): così Qt non chiede le credenziali e non ripete il POST.
    if (!m_autorizzazione.isEmpty())
        richiesta.setRawHeader(QByteArrayLiteral("Authorization"), m_autorizzazione);
    QNetworkReply* risposta = m_rete->post(richiesta, xml);
    QStringList erroriCertificato;
#if QT_CONFIG(ssl)
    // Il registratore ha un certificato fatto da sé, per l'indirizzo IP: si accettano solo questi
    // due errori. Scaduto, revocato, ecc. restano errori (e finiscono nel messaggio).
    if (m_url.scheme() == QLatin1String("https")) {
        QObject::connect(risposta, &QNetworkReply::sslErrors, risposta,
                         [risposta, &erroriCertificato](const QList<QSslError>& errori) {
                             QList<QSslError> ammessi;
                             for (const auto& e : errori) {
                                 if (e.error() == QSslError::SelfSignedCertificate
                                     || e.error() == QSslError::HostNameMismatch)
                                     ammessi << e;
                                 else
                                     erroriCertificato << e.errorString();
                             }
                             risposta->ignoreSslErrors(ammessi);
                         });
    }
#endif
    QEventLoop ciclo;
    QObject::connect(risposta, &QNetworkReply::finished, &ciclo, &QEventLoop::quit);
    ciclo.exec(QEventLoop::ExcludeUserInputEvents);

    const int http = risposta->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto errore = risposta->error();
    const QString testoErrore = risposta->errorString();
    esito.corpo = risposta->readAll();
    risposta->deleteLater();

    if (errore == QNetworkReply::NoError && http == 200) {
        esito.ricevuta = true;
        return esito;
    }
    if (http == 401 || http == 403) {
        esito.errore = m_autorizzazione.isEmpty()
            ? QStringLiteral("il registratore chiede utente e password del servizio XML (Impostazioni > Registratore)")
            : QStringLiteral("utente o password del servizio XML non accettati dal registratore");
        return esito;
    }
    if (http != 0) {
        esito.errore = QStringLiteral("il registratore ha risposto HTTP %1 (servizio XML attivo?)").arg(http);
        return esito;
    }
    if (!erroriCertificato.isEmpty() || errore == QNetworkReply::SslHandshakeFailedError) {
        // La richiesta non è partita: nessun dubbio che sia stata eseguita.
        esito.errore = QStringLiteral("collegamento HTTPS a %1 rifiutato: %2")
                           .arg(m_url.authority(),
                                erroriCertificato.isEmpty() ? testoErrore : erroriCertificato.join(QStringLiteral("; ")));
        return esito;
    }
    switch (errore) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::HostNotFoundError:
        esito.errore = QStringLiteral("collegamento a %1 non riuscito").arg(m_url.authority());
        break;
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::TimeoutError:
        esito.forseEseguita = true;
        esito.errore = QStringLiteral("nessuna risposta da %1 entro %2 secondi").arg(m_url.authority()).arg(attesaMs / 1000);
        break;
    default:
        esito.forseEseguita = true;
        esito.errore = testoErrore;
        break;
    }
    return esito;
}

// --- Risposte ----------------------------------------------------------------------------------

QString RispostaCustom::valore(const QString& nome) const
{
    const QString coda = QLatin1Char('/') + nome;
    for (const auto& [percorso, testo] : valori)
        if (percorso == nome || percorso.endsWith(coda))
            return testo;
    return {};
}

bool RispostaCustom::contiene(const QString& nome) const
{
    const QString coda = QLatin1Char('/') + nome;
    for (const auto& [percorso, testo] : valori)
        if (percorso == nome || percorso.endsWith(coda))
            return true;
    return false;
}

RispostaCustom leggiRispostaCustom(const QByteArray& xml)
{
    RispostaCustom r;
    QXmlStreamReader lettore(xml);
    QStringList percorso;
    QString testo;
    bool foglia = false;
    while (!lettore.atEnd()) {
        switch (lettore.readNext()) {
        case QXmlStreamReader::StartElement:
            if (percorso.isEmpty()) {
                r.radice = lettore.name().toString();
                r.successo = lettore.attributes().value(QStringLiteral("success")).toString().compare(
                                 QStringLiteral("true"), Qt::CaseInsensitive) == 0;
                r.stato = lettore.attributes().value(QStringLiteral("status")).toInt();
            }
            percorso << lettore.name().toString();
            testo.clear();
            foglia = true;
            break;
        case QXmlStreamReader::Characters:
            testo += lettore.text();
            break;
        case QXmlStreamReader::EndElement:
            if (foglia && percorso.size() > 1)
                r.valori.append({percorso.mid(1).join(QLatin1Char('/')), testo.trimmed()});
            percorso.removeLast();
            foglia = false;
            testo.clear();
            break;
        default:
            break;
        }
    }
    r.valida = !lettore.hasError() && !r.radice.isEmpty();
    return r;
}

QString messaggioErroreCustom(int stato)
{
    switch (stato) {
    case 3:  return QStringLiteral("Valore non valido nella richiesta al registratore.");
    case 5:  return QStringLiteral("Operazione non possibile: chiudere i documenti in corso e riprovare.");
    case 8:  return QStringLiteral("Operazione già eseguita.");
    case 9:  return QStringLiteral("Totale del documento troppo alto.");
    case 10: return QStringLiteral("Totale giornaliero troppo alto: fare la chiusura.");
    case 11: return QStringLiteral("Importo non valido.");
    case 12: case 13: case 14: case 22:
        return QStringLiteral("Data o ora non valide sul registratore.");
    case 16: return QStringLiteral("Carta finita: sostituire il rotolo.");
    case 18: return QStringLiteral("Manca l'intestazione del registratore.");
    case 21: return QStringLiteral("Il registratore sta ricevendo un altro documento: attendere e riprovare.");
    case 23: return QStringLiteral("Totale negativo.");
    case 25: return QStringLiteral("Pagamento non completo.");
    case 28: return QStringLiteral("Aliquota IVA non programmata sul registratore.");
    case 30: return QStringLiteral("Giornale elettronico pieno: sostituirlo.");
    case 33: return QStringLiteral("Giornale elettronico assente.");
    case 46: return QStringLiteral("Resto non ammesso per questo tipo di pagamento.");
    case 47: case 82: return QStringLiteral("Registratore non fiscalizzato o non attivato.");
    case 54: case 61: case 70:
        return QStringLiteral("Serve la chiusura giornaliera (Z) prima di continuare.");
    case 55: return QStringLiteral("Il registratore è in modalità addestramento.");
    case 57: return QStringLiteral("Data e ora non impostate sul registratore.");
    case 64: case 37: return QStringLiteral("Coperchio della carta aperto.");
    case 67: return QStringLiteral("Errore della taglierina: chiamare l'assistenza.");
    case 71: return QStringLiteral("Seconda chiusura non ammessa: serve almeno una vendita.");
    case 73: return QStringLiteral("Verifica periodica scaduta: chiamare l'assistenza.");
    case 75: case 76: case 48:
        return QStringLiteral("Registratore occupato: riprovare tra qualche secondo.");
    case 84: return QStringLiteral("Certificato del registratore scaduto: chiamare l'assistenza.");
    default: break;
    }
    return QStringLiteral("Errore %1 del registratore.").arg(stato);
}

TotaliChiusura totaliDaGiornalieri(const RispostaCustom& r)
{
    TotaliChiusura t;
    if (!r.valida || !r.successo || !r.contiene(QStringLiteral("receiptsTot")))
        return t;
    t.presenti = true;
    t.vendite = importoCustom(r.valore(QStringLiteral("receiptsTot")));
    t.documenti = r.valore(QStringLiteral("receiptsNum")).toInt();
    t.resi = importoCustom(r.valore(QStringLiteral("telematicRefundRecTot")));
    t.annulli = importoCustom(r.valore(QStringLiteral("telematicCancelRecTot")));
    t.totale = t.vendite - t.annulli - t.resi;

    // Gruppi IVA: vendite meno resi meno annullati, per aliquota.
    const auto somma = [&](const QString& gruppo, int segno) {
        const QString marca = gruppo + QLatin1Char('/');
        QMap<QString, QPair<int, Money>> voci;   // vat1 -> (aliquota, lordo)
        for (const auto& [percorso, testo] : r.valori) {
            const int i = percorso.indexOf(marca);
            if (i < 0)
                continue;
            const QStringList parti = percorso.mid(i + marca.size()).split(QLatin1Char('/'));
            if (parti.size() != 2)
                continue;
            if (parti[1] == QStringLiteral("rate"))
                voci[parti[0]].first = aliquotaCustom(testo);
            else if (parti[1] == QStringLiteral("gross"))
                voci[parti[0]].second = importoCustom(testo);
        }
        for (const auto& [aliquota, lordo] : voci) {
            if (lordo.isZero())
                continue;
            t.perAliquota[aliquota] += segno > 0 ? lordo : -lordo;
        }
    };
    somma(QStringLiteral("vatSalesTickets"), 1);
    somma(QStringLiteral("vatRefundTickets"), -1);
    somma(QStringLiteral("vatCanceledTickets"), -1);
    return t;
}

QMap<int, int> aliquoteDaRisposta(const RispostaCustom& r)
{
    static const QRegularExpression voce(QStringLiteral("(?:^|/)vatTotals/vat(\\d+)/rate$"));
    QMap<int, int> aliquote;
    for (const auto& [percorso, testo] : r.valori) {
        const auto m = voce.match(percorso);
        if (m.hasMatch())
            aliquote[m.captured(1).toInt()] = aliquotaCustom(testo);
    }
    return aliquote;
}

namespace {
QString percentuale(int bp)
{
    return QString::number(bp / 100.0, 'g', 4).replace(QLatin1Char('.'), QLatin1Char(',')) + QLatin1Char('%');
}
} // namespace

QString descriviAliquote(const QMap<int, int>& programmate)
{
    QStringList parti;
    for (auto it = programmate.cbegin(); it != programmate.cend(); ++it)
        if (it.key() <= 5 || it.value() != 0)
            parti << QStringLiteral("%1 = %2").arg(it.key()).arg(percentuale(it.value()));
    return parti.join(QStringLiteral(", "));
}

QStringList controllaAliquote(const QMap<int, int>& programmate, const QList<QPair<int, AliquotaIva>>& reparti,
                              const ConfigurazioneCustom& conf)
{
    QStringList avvisi;
    if (programmate.isEmpty())
        return avvisi;
    for (const auto& [numero, iva] : reparti) {
        const bool natura = !iva.natura.isEmpty();
        const int atteso = natura ? 0 : iva.basisPoints;
        const QString nomeIva = natura ? iva.natura.toUpper() : percentuale(iva.basisPoints);
        const auto impostato = conf.aliquote.constFind(chiaveAliquota(iva));
        if (impostato != conf.aliquote.cend()) {
            const int codice = *impostato;
            if (!programmate.contains(codice))
                avvisi << QStringLiteral("Reparto %1 (%2): il codice IVA %3 impostato in cassa non esiste sul "
                                         "registratore.")
                              .arg(numero).arg(nomeIva).arg(codice);
            else if (programmate.value(codice) != atteso)
                avvisi << QStringLiteral("Reparto %1 (%2): il codice IVA %3 impostato in cassa sul registratore "
                                         "vale %4.")
                              .arg(numero).arg(nomeIva).arg(codice).arg(percentuale(programmate.value(codice)));
            continue;
        }
        if (!natura && !programmate.values().contains(atteso)) {
            avvisi << QStringLiteral("Reparto %1: l'aliquota %2 non è programmata sul registratore.")
                          .arg(numero).arg(nomeIva);
            continue;
        }
        if (programmate.contains(numero) && programmate.value(numero) != atteso)
            avvisi << QStringLiteral("Reparto %1 (%2): l'IVA %1 del registratore vale %3. Controllare il codice IVA "
                                     "del reparto sul registratore, o impostare l'aliquota nella scheda Registratore.")
                          .arg(numero).arg(nomeIva).arg(percentuale(programmate.value(numero)));
    }
    return avvisi;
}

bool RigaIvaRt::haEsenzione() const
{
    const QString e = esenzione.trimmed();
    return !e.isEmpty() && e != QLatin1String("0");
}

std::optional<RigaIvaRt> rigaIvaDaBuffer(const QString& responseBuf)
{
    if (responseBuf.size() < 8)
        return std::nullopt;
    bool okCodice = false, okValore = false;
    RigaIvaRt r;
    r.codice = responseBuf.left(2).toInt(&okCodice);
    r.aliquota = responseBuf.mid(2, 4).toInt(&okValore);
    if (!okCodice || !okValore)
        return std::nullopt;
    r.esenzione = responseBuf.mid(6, 1).trimmed();
    r.programmabile = responseBuf.mid(7, 1) == QLatin1String("1");
    r.descrizione = responseBuf.mid(8, 25).trimmed();
    return r;
}

QString descriviEsenzione(const RigaIvaRt& r)
{
    QString testo = QStringLiteral("Aliquota %1 (%2): ").arg(r.codice).arg(percentuale(r.aliquota));
    if (!r.haEsenzione())
        return testo + QStringLiteral("nessuna natura di esenzione")
               + (r.descrizione.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(r.descrizione));
    return testo + QStringLiteral("esenzione %1").arg(r.esenzione)
           + (r.descrizione.isEmpty() ? QString() : QStringLiteral(" — %1").arg(r.descrizione));
}

QStringList controllaEsenzioni(const QList<RigaIvaRt>& righe)
{
    QStringList avvisi;
    for (const auto& r : righe)
        if (r.aliquota == 0 && !r.haEsenzione())
            avvisi << QStringLiteral("Aliquota %1 (0%) senza natura di esenzione: se si vendono articoli "
                                     "esenti, impostare sul registratore la natura (N1-N6) indicata dal "
                                     "commercialista.")
                          .arg(r.codice);
    return avvisi;
}

QList<int> codiciAZero(const QMap<int, int>& programmate, const ConfigurazioneCustom& conf)
{
    QList<int> codici;
    const auto usati = conf.aliquote.values();
    for (auto it = programmate.cbegin(); it != programmate.cend(); ++it)
        if (it.value() == 0 && (it.key() <= 5 || usati.contains(it.key())))
            codici << it.key();
    return codici;
}

// --- Configurazione ----------------------------------------------------------------------------

QString chiavePagamento(TipoPagamento t)
{
    switch (t) {
    case TipoPagamento::Contanti:    return QStringLiteral("contanti");
    case TipoPagamento::Carta:       return QStringLiteral("carta");
    case TipoPagamento::Bancomat:    return QStringLiteral("bancomat");
    case TipoPagamento::Satispay:    return QStringLiteral("satispay");
    case TipoPagamento::BuonoPasto:  return QStringLiteral("buonopasto");
    case TipoPagamento::NonRiscosso: return QStringLiteral("nonriscosso");
    }
    return {};
}

namespace {
const QList<TipoPagamento> kTipiPagamento{TipoPagamento::Contanti, TipoPagamento::Carta, TipoPagamento::Bancomat,
                                          TipoPagamento::Satispay, TipoPagamento::BuonoPasto,
                                          TipoPagamento::NonRiscosso};

QList<QPair<QString, QString>> coppie(const QString& testo)
{
    QList<QPair<QString, QString>> out;
    static const QRegularExpression separatori(QStringLiteral("[;,\\s]+"));
    for (const QString& voce : testo.split(separatori, Qt::SkipEmptyParts)) {
        const int uguale = voce.indexOf(QLatin1Char('='));
        if (uguale > 0)
            out.append({voce.left(uguale).trimmed(), voce.mid(uguale + 1).trimmed()});
    }
    return out;
}
} // namespace

ConfigurazioneCustom ConfigurazioneCustom::predefinita()
{
    // Righe della tabella "(520) Modalità pagamento" della K3-F del negozio (configurazione esportata
    // il 17/12/2026, firmware 15.04.05): 1 CONTANTI, 2 ASSEGNI, 3 CARTA DI CREDITO (elettronico),
    // 4 PAGAMENTO GENERICO, 5 BUONO PASTO, 6 SOSPESO (non riscosso), 7 CREDITO, 8 PAGAMENTO
    // DIGITALE (elettronico), 9 CUSTOM PAY, ... La riga 0 non esiste: paymentType="0" -> status 3.
    // Si cambiano da Impostazioni > Registratore.
    ConfigurazioneCustom c;
    c.pagamenti = {{TipoPagamento::Contanti, 1},  {TipoPagamento::Carta, 3},      {TipoPagamento::Bancomat, 3},
                   {TipoPagamento::Satispay, 8},  {TipoPagamento::BuonoPasto, 5}, {TipoPagamento::NonRiscosso, 6}};
    return c;
}

ConfigurazioneCustom ConfigurazioneCustom::daTesto(const QString& pagamenti, const QString& aliquote)
{
    auto c = predefinita();
    for (const auto& [chiave, valore] : coppie(pagamenti)) {
        // paymentType 1-30 (manuale pag. 99). Un "/n" finale (index, salvato dal 16/12/2026) si
        // ignora: nel protocollo Custom non esiste.
        bool ok = false;
        const int n = valore.section(QLatin1Char('/'), 0, 0).trimmed().toInt(&ok);
        if (!ok || n < 1 || n > 30)
            continue;
        for (const auto tipo : kTipiPagamento)
            if (chiave.compare(chiavePagamento(tipo), Qt::CaseInsensitive) == 0)
                c.pagamenti[tipo] = n;
    }
    for (const auto& [chiave, valore] : coppie(aliquote)) {
        const int idVat = valore.toInt();
        if (idVat <= 0)
            continue;
        bool numero = false;
        int bp = chiave.toInt(&numero);
        if (numero) {
            if (bp > 0 && bp <= 100)
                bp *= 100;   // "22" = 22%
            c.aliquote[QString::number(bp)] = idVat;
        } else {
            c.aliquote[chiave.toUpper()] = idVat;
        }
    }
    return c;
}

QString ConfigurazioneCustom::testoPagamenti() const
{
    QStringList parti;
    for (const auto tipo : kTipiPagamento) {
        if (!pagamenti.contains(tipo))
            continue;
        parti << QStringLiteral("%1=%2").arg(chiavePagamento(tipo)).arg(pagamenti.value(tipo));
    }
    return parti.join(QStringLiteral("; "));
}

QString ConfigurazioneCustom::testoAliquote() const
{
    QStringList parti;
    for (auto it = aliquote.cbegin(); it != aliquote.cend(); ++it)
        parti << QStringLiteral("%1=%2").arg(it.key()).arg(it.value());
    return parti.join(QStringLiteral("; "));
}

// --- Richieste ---------------------------------------------------------------------------------

QByteArray xmlScontrino(const Carrello& carrello, const ConfigurazioneCustom& conf)
{
    ScrittoreXml xml(QStringLiteral("printerFiscalReceipt"));
    xml.comando(QStringLiteral("beginFiscalReceipt"));
    // Lotteria degli scontrini, prima degli articoli. DA VERIFICARE sul registratore vero (serve
    // il firmware con la lotteria): se lo rifiuta, si toglie il codice e si rifà lo scontrino.
    if (const auto lotteria = carrello.codiceLotteriaUtile(); !lotteria.isEmpty())
        xml.comando(QStringLiteral("setLotteryCode"), {{QStringLiteral("code"), lotteria}});
    scriviRighe(xml, carrello, conf);
    // Codice fiscale / partita IVA del cliente (pitch "B", manuale Web Services pag. 55): il
    // registratore lo stampa e lo registra nel documento commerciale (spese detraibili).
    // Posizione dopo le righe e prima dei pagamenti: DA VERIFICARE sul registratore vero.
    if (!carrello.codiceFiscale().isEmpty())
        xml.comando(QStringLiteral("fixedLines"), {{QStringLiteral("description"), carrello.codiceFiscale()},
                                                   {QStringLiteral("pitch"), QStringLiteral("B")}});
    if (carrello.pagamenti().isEmpty())
        scriviPagamento(xml, TipoPagamento::Contanti, carrello.totale(), conf);
    for (const auto& p : carrello.pagamenti())
        scriviPagamento(xml, p.tipo, p.importo, conf);
    if (conf.barcode > 0 && !carrello.codiceBarre().isEmpty())
        scriviBarcode(xml, conf.barcode, carrello.codiceBarre());
    // Chiusura con taglio (manuale Web Services pag. 49): con endFiscalReceipt la K3-F si ferma
    // dopo importo e IVA, senza stampare la fine del documento né tagliare (provato il 24/12/2026)
    xml.comando(QStringLiteral("endFiscalReceiptCut"));
    return xml.fine();
}

QByteArray xmlReso(const Carrello& righeRese, const RiferimentoDocumento& rif, const QString& matricolaPropria,
                   const ConfigurazioneCustom& conf, bool soloVerifica)
{
    ScrittoreXml xml(QStringLiteral("printerFiscalReceipt"));
    xml.comando(QStringLiteral("beginRtDocRefund"), riferimento(rif, matricolaPropria, soloVerifica));
    if (!soloVerifica) {
        scriviRighe(xml, righeRese, conf);
        // Il rimborso come è stato dato: con la carta segnata in contanti, i pagamenti elettronici
        // che il registratore dichiara nella chiusura non tornerebbero con quelli del POS.
        scriviPagamento(xml, righeRese.pagamenti().isEmpty() ? TipoPagamento::Contanti : righeRese.pagamenti().first().tipo,
                        righeRese.totale(), conf);
        xml.comando(QStringLiteral("endFiscalReceiptCut"));
    }
    return xml.fine();
}

QByteArray xmlAnnullo(const RiferimentoDocumento& rif, const QString& matricolaPropria, bool soloVerifica)
{
    ScrittoreXml xml(QStringLiteral("printerFiscalReceipt"));
    xml.comando(QStringLiteral("beginRtDocAnnulment"), riferimento(rif, matricolaPropria, soloVerifica));
    if (!soloVerifica)
        xml.comando(QStringLiteral("endFiscalReceiptCut"));
    return xml.fine();
}

QByteArray xmlComando(const QString& tag, const QList<QPair<QString, QString>>& attributi)
{
    ScrittoreXml xml(QStringLiteral("printerCommand"));
    xml.comando(tag, attributi);
    return xml.fine();
}

QByteArray xmlChiusuraZ()
{
    ScrittoreXml xml(QStringLiteral("printerFiscalReport"));
    xml.comando(QStringLiteral("printZReport"), {{QStringLiteral("description"), QString()}});
    return xml.fine();
}

QByteArray xmlRistampa()
{
    // printDuplicateReceipt è un comando di printerFiscalReceipt; da solo, fuori da uno scontrino.
    ScrittoreXml xml(QStringLiteral("printerFiscalReceipt"));
    xml.comando(QStringLiteral("printDuplicateReceipt"));
    return xml.fine();
}

QByteArray xmlNonFiscale(const QStringList& righe)
{
    // Documento gestionale (non fiscale): non entra nei corrispettivi. Serve a provare la stampa
    // senza emettere scontrini, anche su un registratore già in servizio.
    ScrittoreXml xml(QStringLiteral("printerNotFiscal"));   // manuale pag. 120
    xml.comando(QStringLiteral("beginNotFiscal"));
    for (const auto& r : righe)
        xml.comando(QStringLiteral("printNormal"),
                    {{QStringLiteral("font"), QStringLiteral("1")},
                     {QStringLiteral("data"), testoStampabile(r, kMessaggio)}});
    xml.comando(QStringLiteral("endNotFiscal"));
    return xml.fine();
}

// --- Controllo preventivo e simulazione non fiscale ----------------------------------------------

namespace {

// Importi del protocollo: fino a 9 cifre in centesimi (es. payment="000000900"), 9.999.999,99 euro.
constexpr qint64 kImportoMassimo = 999999999;

QString nomeRiga(const RigaCarrello& r)
{
    return r.descrizione.trimmed().isEmpty() ? QStringLiteral("(senza descrizione)") : r.descrizione.trimmed();
}

// Aliquote italiane che il registratore conosce; a 0 serve la natura (N1-N6, anche N2.1 ecc.).
bool aliquotaPrevista(const AliquotaIva& iva)
{
    if (!iva.natura.isEmpty())
        return iva.basisPoints == 0
            && QRegularExpression(QStringLiteral("^N[1-6](\\.[0-9])?$")).match(iva.natura.toUpper()).hasMatch();
    return iva.basisPoints == 400 || iva.basisPoints == 500 || iva.basisPoints == 1000 || iva.basisPoints == 2200;
}

bool codiceFiscaleValido(const QString& cf)
{
    static const QRegularExpression persona(QStringLiteral("^[A-Z0-9]{16}$"));
    static const QRegularExpression partitaIva(QStringLiteral("^[0-9]{11}$"));
    const QString c = cf.trimmed().toUpper();
    return persona.match(c).hasMatch() || partitaIva.match(c).hasMatch();
}

// Reparto valido per il registratore: vuoto o "0" = nessun reparto (si usa idVat), altrimenti 1-99.
bool repartoIndicato(const QString& reparto)
{
    const QString r = reparto.trimmed();
    return !r.isEmpty() && r != QLatin1String("0");
}

QString etichettaIva(const AliquotaIva& iva)
{
    if (!iva.natura.isEmpty())
        return iva.natura.toUpper();
    QString testo = QString::number(iva.basisPoints / 100);
    if (const int decimali = iva.basisPoints % 100; decimali != 0)
        testo += decimali % 10 == 0 ? QStringLiteral(",%1").arg(decimali / 10)
                                    : QStringLiteral(",%1").arg(decimali, 2, 10, QLatin1Char('0'));
    return testo + QLatin1Char('%');
}

// Una riga di stampa della simulazione: testo già lungo al massimo "colonne", in grassetto o no.
struct RigaStampa {
    QString testo;
    bool grassetto = false;
};

QString centrata(const QString& testo, int colonne)
{
    const QString t = testo.left(colonne);
    return QString((colonne - t.size()) / 2, QLatin1Char(' ')) + t;
}

// Testo a sinistra e importo allineato a destra, come sullo scontrino fiscale.
QString dueColonne(const QString& sinistra, const QString& destra, int colonne)
{
    const QString s = sinistra.left(std::max(0, colonne - int(destra.size()) - 1));
    return s + QString(std::max(1, colonne - int(s.size()) - int(destra.size())), QLatin1Char(' ')) + destra;
}

QList<RigaStampa> impaginaSimulazione(const Carrello& carrello, const ConfigurazioneCustom& conf,
                                       const QDateTime& quando, int colonne)
{
    Q_UNUSED(conf)
    const QString titolo = QStringLiteral("*** SIMULAZIONE - NON FISCALE ***");
    const QString linea(colonne, QLatin1Char('-'));
    QList<RigaStampa> out;
    out.append({centrata(titolo, colonne), true});
    out.append({centrata(QStringLiteral("DOCUMENTO GESTIONALE DI PROVA"), colonne)});
    out.append({centrata(quando.toString(QStringLiteral("dd/MM/yyyy HH:mm")), colonne)});
    out.append({linea});

    for (const auto& r : carrello.righe()) {
        // La descrizione esce come la stamperebbe il registratore: 22 caratteri, senza accenti.
        const QString descrizione = testoStampabile(r.descrizione, kDescrizione);
        if (r.quantita != Quantita::pezzi(1))
            out.append({QStringLiteral("  ") + testoStampabile(QStringLiteral("%1 x %2").arg(r.quantita.toString(),
                                                                                           r.prezzoUnitario.toString()),
                                                               colonne - 2)});
        QString sinistra = descrizione.leftJustified(kDescrizione, QLatin1Char(' '));
        if (repartoIndicato(r.reparto))
            sinistra += QStringLiteral(" R%1").arg(r.reparto.trimmed());
        sinistra += QLatin1Char(' ') + etichettaIva(r.iva);
        out.append({dueColonne(sinistra, (r.prezzoUnitario * r.quantita).toString(), colonne)});
        if (r.sconto > Money()) {
            const QString nome = r.scontoPromo == r.sconto && !r.promozione.isEmpty()
                                     ? testoStampabile(r.promozione.toUpper(), kDescrizione)
                                     : QStringLiteral("SCONTO");
            out.append({dueColonne(QStringLiteral("  ") + nome, (-r.sconto).toString(), colonne)});
        }
    }

    out.append({linea});
    out.append({dueColonne(QStringLiteral("TOTALE EURO"), carrello.totale().toString(), colonne), true});
    const auto pagamenti = carrello.pagamenti().isEmpty()
                               ? QList<Pagamento>{{TipoPagamento::Contanti, carrello.totale()}}
                               : carrello.pagamenti();
    for (const auto& p : pagamenti)
        out.append({dueColonne(testoStampabile(nomePagamento(p.tipo).toUpper(), kDescrizione), p.importo.toString(), colonne)});
    if (carrello.residuo() < Money())
        out.append({dueColonne(QStringLiteral("RESTO"), (-carrello.residuo()).toString(), colonne)});
    const auto iva = carrello.riepilogoIva();
    for (auto it = iva.cbegin(); it != iva.cend(); ++it)
        if (it.value().imposta > Money())
            out.append({dueColonne(QStringLiteral("DI CUI IVA %1").arg(etichettaIva({it.key(), {}})),
                                   it.value().imposta.toString(), colonne)});
    if (!carrello.codiceFiscale().isEmpty())
        out.append({testoStampabile(QStringLiteral("C.F./P.IVA CLIENTE: %1").arg(carrello.codiceFiscale()), colonne)});
    if (const auto lotteria = carrello.codiceLotteriaUtile(); !lotteria.isEmpty())
        out.append({testoStampabile(QStringLiteral("CODICE LOTTERIA: %1").arg(lotteria), colonne)});
    out.append({linea});
    out.append({centrata(QStringLiteral("NON VALIDO AI FINI FISCALI"), colonne)});
    out.append({centrata(titolo, colonne), true});
    return out;
}

} // namespace

ValidazioneScontrino validaScontrinoCustom(const Carrello& carrello, const ConfigurazioneCustom& conf)
{
    ValidazioneScontrino v;
    if (carrello.vuoto()) {
        v.errori << QStringLiteral("Scontrino vuoto.");
        return v;
    }

    Money somma;
    for (const auto& r : carrello.righe()) {
        const QString nome = nomeRiga(r);
        // Descrizione: il registratore stampa ASCII, al massimo 22 caratteri
        const QString pulita = testoStampabile(r.descrizione, 1000);
        if (pulita.isEmpty())
            v.errori << QStringLiteral("\"%1\": descrizione vuota o senza caratteri stampabili.").arg(nome);
        else if (pulita != r.descrizione.simplified())
            v.avvisi << QStringLiteral("\"%1\": caratteri non stampabili cambiati, esce \"%2\".")
                            .arg(nome, pulita.left(kDescrizione));
        if (pulita.size() > kDescrizione)
            v.avvisi << QStringLiteral("\"%1\": descrizione tagliata a %2 caratteri: \"%3\".")
                            .arg(nome).arg(kDescrizione).arg(pulita.left(kDescrizione));

        // Reparto 1-99, oppure l'aliquota associata a un'IVA del registratore
        if (repartoIndicato(r.reparto)) {
            bool numero = false;
            const int reparto = r.reparto.trimmed().toInt(&numero);
            if (!numero || reparto < 1 || reparto > 99)
                v.errori << QStringLiteral("\"%1\": reparto \"%2\" non valido (il registratore accetta 1-99).")
                                .arg(nome, r.reparto.trimmed());
        } else if (!conf.aliquote.contains(chiaveAliquota(r.iva))) {
            v.errori << QStringLiteral("\"%1\": senza reparto e con l'aliquota %2 non associata a un'IVA del "
                                       "registratore (Impostazioni > Registratore).")
                            .arg(nome, chiaveAliquota(r.iva));
        }
        if (!aliquotaPrevista(r.iva))
            v.errori << QStringLiteral("\"%1\": aliquota IVA %2 non prevista (22%, 10%, 5%, 4% o 0% con natura N1-N6).")
                            .arg(nome, etichettaIva(r.iva));

        // Importi
        if (r.quantita <= Quantita())
            v.errori << QStringLiteral("\"%1\": quantità non valida.").arg(nome);
        if (r.prezzoUnitario < Money())
            v.errori << QStringLiteral("\"%1\": prezzo negativo.").arg(nome);
        const Money lordo = r.prezzoUnitario * r.quantita;
        if (lordo.cents() > kImportoMassimo)
            v.errori << QStringLiteral("\"%1\": importo %2 oltre il massimo del registratore.").arg(nome, lordo.toString());
        if (r.sconto < Money() || r.sconto > lordo)
            v.errori << QStringLiteral("\"%1\": sconto %2 non valido (importo della riga %3).")
                            .arg(nome, r.sconto.toString(), lordo.toString());
        if (lordo.isZero())
            v.avvisi << QStringLiteral("\"%1\": riga a 0,00: verificare che il registratore la accetti.").arg(nome);
        if (r.quantita != Quantita::pezzi(1)) {
            const QString messaggio = QStringLiteral("%1 x %2").arg(r.quantita.toString(), r.prezzoUnitario.toString());
            if (messaggio.size() > kMessaggio)
                v.avvisi << QStringLiteral("\"%1\": riga della quantità tagliata a %2 caratteri.").arg(nome).arg(kMessaggio);
        }
        somma += r.totale();
    }

    // Coerenza: righe, riepilogo IVA e totale devono tornare al centesimo
    const Money totale = carrello.totale();
    if (somma != totale)
        v.errori << QStringLiteral("Totale %1 diverso dalla somma delle righe %2.").arg(totale.toString(), somma.toString());
    Money lordoIva;
    const auto iva = carrello.riepilogoIva();
    for (auto it = iva.cbegin(); it != iva.cend(); ++it) {
        lordoIva += it.value().lordo;
        if (it.value().imponibile + it.value().imposta != it.value().lordo)
            v.errori << QStringLiteral("IVA %1: imponibile + imposta diverso dal lordo.").arg(etichettaIva({it.key(), {}}));
    }
    if (lordoIva != totale)
        v.errori << QStringLiteral("Riepilogo IVA %1 diverso dal totale %2.").arg(lordoIva.toString(), totale.toString());
    if (totale.cents() > kImportoMassimo)
        v.errori << QStringLiteral("Totale %1 oltre il massimo del registratore.").arg(totale.toString());
    if (totale <= Money())
        v.avvisi << QStringLiteral("Totale %1: verificare che il registratore accetti uno scontrino a zero.")
                        .arg(totale.toString());

    // Pagamenti: coprono il totale, il resto solo sui contanti
    Money altri;
    for (const auto& p : carrello.pagamenti()) {
        if (p.importo <= Money())
            v.errori << QStringLiteral("Pagamento %1 di %2 non valido.").arg(nomePagamento(p.tipo), p.importo.toString());
        if (p.tipo != TipoPagamento::Contanti)
            altri += p.importo;
        const int codice = conf.pagamenti.value(p.tipo, 1);
        if (codice < 1 || codice > 30)
            v.errori << QStringLiteral("Pagamento %1: codice del registratore %2 fuori da 1-30.")
                            .arg(nomePagamento(p.tipo)).arg(codice);
    }
    if (!carrello.pagamenti().isEmpty() && carrello.residuo() > Money())
        v.errori << QStringLiteral("Pagamento insufficiente: mancano %1.").arg(carrello.residuo().toString());
    if (altri > totale)
        v.errori << QStringLiteral("Pagamenti elettronici (%1) oltre il totale: il resto si dà solo in contanti.")
                        .arg(altri.toString());

    if (!carrello.codiceFiscale().isEmpty() && !codiceFiscaleValido(carrello.codiceFiscale()))
        v.errori << QStringLiteral("Codice fiscale / partita IVA del cliente \"%1\" non valido (16 caratteri o 11 cifre).")
                        .arg(carrello.codiceFiscale());
    return v;
}

QStringList righeSimulazione(const Carrello& carrello, const ConfigurazioneCustom& conf, const QDateTime& quando,
                             int colonne)
{
    QStringList out;
    for (const auto& r : impaginaSimulazione(carrello, conf, quando, colonne))
        out << r.testo;
    return out;
}

QByteArray xmlScontrinoSimulato(const Carrello& carrello, const ConfigurazioneCustom& conf, const QDateTime& quando)
{
    ScrittoreXml xml(QStringLiteral("printerNotFiscal"));
    xml.comando(QStringLiteral("beginNotFiscal"));
    xml.comando(QStringLiteral("printNotFiscalHeader"));   // intestazione programmata sul registratore
    // font 3 = 42 caratteri, 8 = grassetto 42 caratteri (manuale, printNormal)
    for (const auto& r : impaginaSimulazione(carrello, conf, quando, kColonneCarta80))
        xml.comando(QStringLiteral("printNormal"), {{QStringLiteral("font"), r.grassetto ? QStringLiteral("8") : QStringLiteral("3")},
                                                    {QStringLiteral("data"), r.testo}});
    xml.comando(QStringLiteral("endNotFiscal"));   // chiude e taglia la carta
    return xml.fine();
}

QByteArray xmlProvaStampa(const QDateTime& quando)
{
    // Il minimo indispensabile, senza intestazione: se non esce nemmeno questo, il problema è
    // il registratore e non il contenuto del documento.
    ScrittoreXml xml(QStringLiteral("printerNotFiscal"));
    xml.comando(QStringLiteral("beginNotFiscal"));
    for (const QString& riga : {QStringLiteral("PROVA STAMPA - NON FISCALE"),
                                quando.toString(QStringLiteral("dd/MM/yyyy HH:mm"))})
        xml.comando(QStringLiteral("printNormal"), {{QStringLiteral("font"), QStringLiteral("3")},
                                                    {QStringLiteral("data"), riga}});
    xml.comando(QStringLiteral("endNotFiscal"));
    return xml.fine();
}

QByteArray xmlProvaBarcode(int modo, const QString& codice)
{
    ScrittoreXml xml(QStringLiteral("printerNotFiscal"));
    xml.comando(QStringLiteral("beginNotFiscal"));
    xml.comando(QStringLiteral("printNormal"),
                {{QStringLiteral("font"), QStringLiteral("3")},
                 {QStringLiteral("data"), QStringLiteral("PROVA CODICE A BARRE %1 - NON FISCALE").arg(modo)}});
    scriviBarcode(xml, modo, codice);
    xml.comando(QStringLiteral("endNotFiscal"));
    return xml.fine();
}

// --- Driver ------------------------------------------------------------------------------------

StampanteCustomXml::StampanteCustomXml(std::unique_ptr<TrasportoRt> trasporto, ConfigurazioneCustom conf,
                                       QString matricolaNota)
    : m_trasporto(std::move(trasporto))
    , m_conf(std::move(conf))
    , m_matricola(std::move(matricolaNota))
{
}

StampanteCustomXml::Scambio StampanteCustomXml::invia(const QByteArray& xml, int attesaMs)
{
    Scambio s;
    const auto t = m_trasporto->invia(xml, attesaMs);
    if (!t.ricevuta) {
        s.esitoIgnoto = t.forseEseguita;
        s.errore = QStringLiteral("Registratore non raggiungibile: %1.").arg(t.errore);
        return s;
    }
    s.risposta = leggiRispostaCustom(t.corpo);
    if (!s.risposta.valida) {
        s.esitoIgnoto = true;
        s.errore = QStringLiteral("Risposta del registratore non leggibile.");
        return s;
    }
    if (!s.risposta.successo) {
        s.errore = messaggioErroreCustom(s.risposta.stato);
        return s;
    }
    s.ok = true;
    return s;
}

bool StampanteCustomXml::chiudiRimasto(const Scambio& s)
{
    // Rifiutata l'apertura (begin...): del documento nuovo non è uscito niente, rimandarlo non lo raddoppia
    if (s.ok || s.esitoIgnoto || s.risposta.stato != 5
        || !s.risposta.valore(QStringLiteral("lastCommand")).startsWith(QStringLiteral("begin")))
        return false;
    return invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando).ok;
}

StampanteCustomXml::Scambio StampanteCustomXml::inviaApertura(const QByteArray& xml, int attesaMs)
{
    auto s = invia(xml, attesaMs);
    if (chiudiRimasto(s))
        s = invia(xml, attesaMs);
    return s;
}

bool StampanteCustomXml::leggiInformazioni(QString* errore, int attesaMs)
{
    const auto s = invia(xmlComando(QStringLiteral("getInfo")), attesaMs);
    if (!s.ok) {
        if (errore)
            *errore = s.errore;
        return false;
    }
    const auto& r = s.risposta;
    const QString matricola = r.valore(QStringLiteral("serialNumber"));
    if (!matricola.isEmpty())
        m_matricola = matricola;
    // zSetNumber = chiusure già fatte: i documenti di oggi appartengono alla successiva.
    if (r.contiene(QStringLiteral("zSetNumber")))
        m_azzeramento = r.valore(QStringLiteral("zSetNumber")).toInt() + 1;

    QStringList righe{QStringLiteral("Matricola %1").arg(m_matricola)};
    const auto aggiungi = [&](const QString& nodo, const QString& etichetta) {
        if (r.contiene(nodo))
            righe << QStringLiteral("%1: %2").arg(etichetta, r.valore(nodo));
    };
    aggiungi(QStringLiteral("fiscalized"), QStringLiteral("Fiscalizzato"));
    aggiungi(QStringLiteral("fpuState"), QStringLiteral("Stato"));
    aggiungi(QStringLiteral("zSetNumber"), QStringLiteral("Chiusure fatte"));
    aggiungi(QStringLiteral("ejFilling"), QStringLiteral("Giornale elettronico"));
    aggiungi(QStringLiteral("simulation"), QStringLiteral("Simulazione"));
    aggiungi(QStringLiteral("demoMode"), QStringLiteral("Demo"));
    aggiungi(QStringLiteral("certExpired"), QStringLiteral("Certificato scaduto"));
    m_informazioni = righe.join(QLatin1Char('\n'));
    const QString simulazione = r.valore(QStringLiteral("simulation")).trimmed().toUpper();
    m_addestramento = simulazione == QLatin1String("SI") || simulazione == QLatin1String("1")
                   || simulazione == QLatin1String("TRUE") || simulazione == QLatin1String("YES");
    return true;
}

std::optional<StampanteCustomXml::UltimoDocumento> StampanteCustomXml::ultimoDocumento()
{
    const auto s = invia(xmlComando(QStringLiteral("getVatTotalsOnDemand"),
                                    {{QStringLiteral("vatgroup"), QStringLiteral("0")},
                                     {QStringLiteral("doctype"), QStringLiteral("0")}}),
                         kAttesaComando);
    if (!s.ok)
        return std::nullopt;
    UltimoDocumento u;
    u.numero = s.risposta.valore(QStringLiteral("lastDocument/number")).toInt();
    u.totale = importoCustom(s.risposta.valore(QStringLiteral("lastDocument/total")));
    return u;
}

QMap<int, int> StampanteCustomXml::aliquoteProgrammate(QString* errore)
{
    const auto s = invia(xmlComando(QStringLiteral("getVatTotalsOnDemand"),
                                    {{QStringLiteral("vatgroup"), QStringLiteral("0")},
                                     {QStringLiteral("doctype"), QStringLiteral("0")}}),
                         kAttesaComando);
    if (!s.ok) {
        if (errore)
            *errore = s.errore;
        return {};
    }
    return aliquoteDaRisposta(s.risposta);
}

QList<RigaIvaRt> StampanteCustomXml::righeIva(const QList<int>& codici)
{
    QList<RigaIvaRt> righe;
    for (const int codice : codici) {
        const auto s = invia(xmlComando(QStringLiteral("getVatRate"),
                                        {{QStringLiteral("numVat"), QString::number(codice)}}),
                             kAttesaComando);
        if (!s.ok)
            continue;
        if (auto r = rigaIvaDaBuffer(s.risposta.valore(QStringLiteral("responseBuf"))))
            righe << *r;
    }
    return righe;
}

EsitoFiscale StampanteCustomXml::esitoDaRisposta(const RispostaCustom& r)
{
    EsitoFiscale e;
    e.ok = true;
    e.numeroDocumento = r.valore(QStringLiteral("fiscalDoc")).toInt();
    const int azzeramento = r.valore(QStringLiteral("nClose")).toInt();
    if (azzeramento > 0)
        m_azzeramento = azzeramento;
    e.numeroAzzeramento = m_azzeramento;
    e.dataOra = QDateTime::fromString(r.valore(QStringLiteral("dateTime")), Qt::ISODate);
    if (!e.dataOra.isValid())
        e.dataOra = QDateTime::currentDateTime();
    return e;
}

EsitoFiscale StampanteCustomXml::documento(const QByteArray& xml, std::optional<Money> totaleAtteso)
{
    m_rifiuto = 0;
    if (m_matricola.isEmpty() || m_azzeramento == 0) {
        QString errore;
        if (!leggiInformazioni(&errore))
            return {false, errore};
    }
    // Per una vendita si legge prima l'ultimo documento: se la risposta si perde, dal numero
    // successivo si capisce se lo scontrino è uscito (e non si stampa due volte).
    std::optional<UltimoDocumento> prima;
    const auto incerto = totaleAtteso ? std::exchange(m_incerto, std::nullopt) : std::nullopt;
    const auto giaUscito = [&] {
        return incerto && prima->numero != incerto->numeroPrima && prima->totale == incerto->totale
               && *totaleAtteso == incerto->totale;
    };
    const auto uscito = [&](int numero) {
        EsitoFiscale e;
        e.ok = true;
        e.numeroDocumento = numero;
        e.numeroAzzeramento = m_azzeramento;
        e.dataOra = QDateTime::currentDateTime();
        return e;
    };
    if (totaleAtteso) {
        prima = ultimoDocumento();
        if (!prima) {
            m_incerto = incerto;
            return {false, QStringLiteral("Registratore non raggiungibile o occupato: scontrino non emesso.")};
        }
        // Il tentativo di prima era finito con esito incerto e il cassiere ripete il pagamento:
        // se nel frattempo il registratore ha un documento nuovo con quel totale, lo scontrino
        // era uscito. Si registra quello, senza stamparne un secondo.
        if (giaUscito())
            return uscito(prima->numero);
    }

    m_numeroPrima = prima ? prima->numero : 0;
    auto s = invia(xml, kAttesaDocumento);
    if (chiudiRimasto(s)) {
        if (totaleAtteso) {
            // Chiuso quello di prima, l'ultimo documento è cambiato: si rilegge
            prima = ultimoDocumento();
            if (!prima) {
                m_incerto = incerto;
                return {false, QStringLiteral("Registratore non raggiungibile o occupato: scontrino non emesso.")};
            }
            if (giaUscito())
                return uscito(prima->numero);
            m_numeroPrima = prima->numero;
        }
        s = invia(xml, kAttesaDocumento);
    }
    if (s.ok) {
        auto e = esitoDaRisposta(s.risposta);
        if (e.numeroDocumento == 0) {
            // Senza numero il documento può essere rimasto aperto: finché non si chiude il registratore
            // dà ancora il numero di quello di prima, che non va mai salvato al posto di questo.
            if (s.risposta.valore(QStringLiteral("receiptStep")).toInt() != 0)
                invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando);
            if (totaleAtteso)
                if (const auto dopo = ultimoDocumento();
                    dopo && dopo->numero != prima->numero && dopo->totale == *totaleAtteso)
                    e.numeroDocumento = dopo->numero;
            if (e.numeroDocumento == 0)
                e.avvisi << QStringLiteral("Il documento è uscito, ma il registratore non ha detto il numero: "
                                           "per un reso o un annullo guardarlo sullo scontrino.");
        }
        return e;
    }

    if (s.esitoIgnoto && totaleAtteso) {
        // Senza questa lettura non si sa se lo scontrino è uscito: prima di arrendersi (e lasciare
        // il controllo al cassiere) si riprova, il registratore può essere ancora occupato.
        auto dopo = ultimoDocumento();
        for (int tentativo = 1; !dopo && tentativo < kLettureDopoRispostaPersa; ++tentativo) {
            if (m_pausaRiprova > 0)
                QThread::msleep(m_pausaRiprova);
            dopo = ultimoDocumento();
        }
        const auto trovato = [&] {
            return dopo && dopo->numero != prima->numero && dopo->totale == *totaleAtteso;
        };
        if (trovato())
            return uscito(dopo->numero);
        if (dopo) {
            // La chiusura può far uscire lo scontrino rimasto in sospeso: si guarda ancora prima di dire di no
            invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando);
            dopo = ultimoDocumento();
            if (trovato())
                return uscito(dopo->numero);
        }
        if (dopo) {
            return {false, s.errore + QStringLiteral(" Lo scontrino non è stato emesso.")};
        }
    }
    if (s.esitoIgnoto && totaleAtteso) {
        m_incerto = Incerto{prima->numero, *totaleAtteso};
        return {false, s.errore + QStringLiteral("\nEsito incerto: non si sa se lo scontrino è uscito.\n"
                                                 "Quando il registratore torna a rispondere, ripetere il pagamento "
                                                 "senza cambiare lo scontrino: se era già uscito la cassa lo ritrova "
                                                 "e non lo stampa una seconda volta.")};
    }
    if (s.esitoIgnoto) {
        EsitoFiscale e{false, s.errore + QStringLiteral("\nEsito incerto: controllare sul registratore se il documento "
                                                        "è stato stampato prima di ripeterlo.")};
        e.incerto = true;
        return e;
    }

    m_rifiuto = s.risposta.stato != 0 ? s.risposta.stato : -1;
    // Rifiutato a metà: il documento resta aperto sul registratore e va chiuso.
    if (s.risposta.stato != 21 && s.risposta.stato != 48 && s.risposta.stato != 75 && s.risposta.stato != 76)
        invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando);
    return {false, s.errore};
}

QString StampanteCustomXml::verifica(const QByteArray& xml)
{
    const auto s = inviaApertura(xml, kAttesaComando);
    if (!s.ok)
        return s.errore;
    const QString esito = s.risposta.valore(QStringLiteral("responseBuf")).trimmed();
    if (esito.startsWith(QLatin1Char('0')))
        return QStringLiteral("Documento d'origine non trovato sul registratore.");
    if (esito.startsWith(QLatin1Char('2')))
        return QStringLiteral("Operazione non consentita dal registratore su quel documento "
                              "(già annullato o reso?).");
    return {};
}

EsitoFiscale StampanteCustomXml::stato()
{
    if (m_matricola.isEmpty() || m_azzeramento == 0) {
        QString errore;
        if (!leggiInformazioni(&errore))
            return {false, errore};
    }
    const auto s = invia(xmlComando(QStringLiteral("queryPrinterStatus")), kAttesaComando);
    if (!s.ok)
        return {false, s.errore};
    EsitoFiscale e = esitoDaRisposta(s.risposta);
    e.numeroDocumento = 0;
    const QString stampante = s.risposta.valore(QStringLiteral("printerStatus"));
    QStringList problemi;
    if (stampante.size() >= 5) {
        if (stampante[0] == QLatin1Char('1'))
            problemi << QStringLiteral("coperchio della carta aperto");
        if (stampante[1] == QLatin1Char('1'))
            problemi << QStringLiteral("carta finita");
        if (stampante[3] == QLatin1Char('1'))
            problemi << QStringLiteral("giornale elettronico pieno");
    }
    if (!problemi.isEmpty()) {
        e.ok = false;
        e.errore = QStringLiteral("Registratore: %1.").arg(problemi.join(QStringLiteral(", ")));
    }
    return e;
}

EsitoFiscale StampanteCustomXml::emettiDocumentoCommerciale(const Carrello& carrello)
{
    if (carrello.vuoto())
        return {false, QStringLiteral("Scontrino vuoto")};
    if (carrello.residuo() > Money())
        return {false, QStringLiteral("Pagamento insufficiente")};
    if (m_prova)
        return simulazione(carrello);
    if (const auto errore = controllaRighe(carrello, m_conf); !errore.isEmpty())
        return {false, errore};
    auto e = documento(xmlScontrino(carrello, m_conf), carrello.totale());
    if (e.ok || m_rifiuto == 0 || rifiutoDelRegistratore(m_rifiuto) || m_conf.barcode == 0 || carrello.codiceBarre().isEmpty())
        return e;
    // Forse non gli va bene il codice a barre: la vendita non si ferma per quello, si rifà senza.
    // Il documento rifiutato può essere uscito alla chiusura: documento() lo riconosce da m_incerto
    // (numero nuovo e stesso totale) e non ne stampa un secondo.
    const QString primo = e.errore;
    const int modo = std::exchange(m_conf.barcode, 0);
    m_incerto = Incerto{m_numeroPrima, carrello.totale()};
    e = documento(xmlScontrino(carrello, m_conf), carrello.totale());
    if (!e.ok) {
        m_conf.barcode = modo;   // non era il codice a barre
        return e;
    }
    annota(QStringLiteral("codice a barre rifiutato (modo %1): %2").arg(modo).arg(primo));
    e.avvisi << QStringLiteral("Il registratore non ha accettato il codice a barre in fondo allo scontrino: fino al riavvio "
                               "della cassa gli scontrini escono senza. Rifare «Prova barcode» in Impostazioni > Registratore.");
    return e;
}

void StampanteCustomXml::annota(const QString& testo)
{
    if (auto* registro = dynamic_cast<TrasportoConRegistro*>(m_trasporto.get()))
        registro->nota(testo);
}

EsitoFiscale StampanteCustomXml::simulazione(const Carrello& carrello)
{
    // 1. Controllo preventivo: gli errori sono scontrini che il registratore vero rifiuterebbe.
    const auto v = validaScontrinoCustom(carrello, m_conf);
    annota(QStringLiteral("SIMULAZIONE NON FISCALE - controllo preventivo: %1 errori, %2 avvisi, totale %3")
               .arg(v.errori.size()).arg(v.avvisi.size()).arg(carrello.totale().toString()));
    for (const auto& e : v.errori)
        annota(QStringLiteral("  ERRORE: ") + e);
    for (const auto& a : v.avvisi)
        annota(QStringLiteral("  avviso: ") + a);
    // Lo scontrino fiscale che si sarebbe mandato, per confrontarlo (non inviato)
    annota(QStringLiteral("  scontrino fiscale equivalente (NON inviato):\n") + QString::fromUtf8(xmlScontrino(carrello, m_conf)));
    if (!v.ok())
        return {false, QStringLiteral("SIMULAZIONE: lo scontrino vero sarebbe rifiutato dal registratore.\n- %1")
                           .arg(v.errori.join(QStringLiteral("\n- ")))};

    // 2. Documento non fiscale con le stesse righe (richiesta e risposta finiscono nel registro).
    const QDateTime quando = QDateTime::currentDateTime();
    const auto s = inviaApertura(xmlScontrinoSimulato(carrello, m_conf, quando), kAttesaDocumento);
    if (!s.ok) {
        // Rifiutato a metà: il documento non fiscale resta aperto e va chiuso.
        if (!s.esitoIgnoto)
            invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando);
        annota(QStringLiteral("SIMULAZIONE non riuscita: ") + s.errore);
        return {false, QStringLiteral("SIMULAZIONE non stampata: %1").arg(s.errore)};
    }
    annota(QStringLiteral("SIMULAZIONE stampata"));
    EsitoFiscale e;
    e.ok = true;
    e.numeroAzzeramento = m_azzeramento;
    e.numeroDocumento = 0;   // nessun documento fiscale
    e.dataOra = quando;
    e.avvisi = v.avvisi;
    return e;
}

EsitoFiscale StampanteCustomXml::rifiutoInProva(const QString& operazione)
{
    annota(QStringLiteral("SIMULAZIONE: %1 rifiutato (modalità prova)").arg(operazione));
    return {false, QStringLiteral("Modalità prova attiva: %1 non si fa, sarebbe un documento fiscale vero.\n"
                                  "Per farlo togliere la modalità prova (Impostazioni > Registratore) e riavviare la cassa.")
                       .arg(operazione)};
}

EsitoFiscale StampanteCustomXml::reso(const Carrello& righeRese, const RiferimentoDocumento& rif)
{
    if (m_prova)
        return rifiutoInProva(QStringLiteral("il reso"));
    if (righeRese.vuoto())
        return {false, QStringLiteral("Nessuna riga da rendere")};
    if (rif.numeroAzzeramento <= 0 || rif.numeroDocumento <= 0 || !rif.data.isValid())
        return {false, QStringLiteral("Il documento d'origine non ha il numero del registratore.")};
    if (const auto errore = controllaRighe(righeRese, m_conf); !errore.isEmpty())
        return {false, errore};
    if (const auto errore = verifica(xmlReso(righeRese, rif, m_matricola, m_conf, true)); !errore.isEmpty())
        return {false, errore};
    return documento(xmlReso(righeRese, rif, m_matricola, m_conf, false), std::nullopt);
}

EsitoFiscale StampanteCustomXml::annullo(const RiferimentoDocumento& rif)
{
    if (m_prova)
        return rifiutoInProva(QStringLiteral("l'annullo"));
    if (rif.numeroAzzeramento <= 0 || rif.numeroDocumento <= 0 || !rif.data.isValid())
        return {false, QStringLiteral("Il documento d'origine non ha il numero del registratore.")};
    if (const auto errore = verifica(xmlAnnullo(rif, m_matricola, true)); !errore.isEmpty())
        return {false, errore};
    auto e = documento(xmlAnnullo(rif, m_matricola, false), std::nullopt);
    // Risposta persa: prima dell'invio il documento si poteva annullare; se adesso il registratore
    // dice di no, l'annullo è uscito. Altrimenti la vendita resterebbe buona solo sul gestionale.
    for (int tentativo = 0; e.incerto && tentativo < kLettureDopoRispostaPersa; ++tentativo) {
        if (tentativo > 0 && m_pausaRiprova > 0)
            QThread::msleep(m_pausaRiprova);
        const auto s = invia(xmlAnnullo(rif, m_matricola, true), kAttesaComando);
        if (!s.ok)
            continue;
        if (!s.risposta.valore(QStringLiteral("responseBuf")).trimmed().startsWith(QLatin1Char('2')))
            break;
        e = {};
        e.ok = true;
        e.numeroAzzeramento = m_azzeramento;
        e.dataOra = QDateTime::currentDateTime();
    }
    return e;
}

EsitoFiscale StampanteCustomXml::chiusuraGiornaliera()
{
    if (m_prova)
        return rifiutoInProva(QStringLiteral("la chiusura Z"));
    if (m_azzeramento == 0)
        leggiInformazioni();
    const int azzeramento = m_azzeramento;

    // I contatori del giorno si leggono prima: la Z li azzera.
    TotaliChiusura totali;
    if (const auto g = invia(xmlComando(QStringLiteral("getDailyTotals")), kAttesaComando); g.ok)
        totali = totaliDaGiornalieri(g.risposta);

    const auto s = invia(xmlChiusuraZ(), kAttesaChiusura);
    if (!s.ok) {
        if (!s.esitoIgnoto)
            return {false, s.errore};
        // Risposta persa: se il registratore conta una chiusura in più, la Z è uscita e si registra.
        bool uscita = false;
        for (int tentativo = 0; azzeramento > 0 && !uscita && tentativo < kLettureDopoRispostaPersa; ++tentativo) {
            if (tentativo > 0 && m_pausaRiprova > 0)
                QThread::msleep(m_pausaRiprova);
            uscita = leggiInformazioni() && m_azzeramento > azzeramento;
        }
        if (!uscita) {
            EsitoFiscale e{false, s.errore + QStringLiteral("\nControllare sul registratore se la chiusura è stata "
                                                            "stampata prima di ripeterla.")};
            e.incerto = true;
            return e;
        }
    }

    EsitoFiscale e;
    e.ok = true;
    e.dataOra = QDateTime::fromString(s.risposta.valore(QStringLiteral("dateTime")), Qt::ISODate);
    if (!e.dataOra.isValid())
        e.dataOra = QDateTime::currentDateTime();
    e.totali = totali;
    // Dopo la Z il registratore dice quante chiusure ha fatto: l'ultima è questa.
    if (leggiInformazioni() && m_azzeramento > 1) {
        e.numeroAzzeramento = m_azzeramento - 1;
    } else {
        e.numeroAzzeramento = azzeramento;
        m_azzeramento = azzeramento > 0 ? azzeramento + 1 : 0;
    }
    return e;
}

EsitoFiscale StampanteCustomXml::ristampaUltimoDocumento()
{
    const auto s = invia(xmlRistampa(), kAttesaDocumento);
    if (!s.ok)
        return {false, s.errore};
    return {true};
}

EsitoFiscale StampanteCustomXml::provaStampa(int attesaMs)
{
    annota(QStringLiteral("PROVA STAMPA (non fiscale)"));
    const auto s = inviaApertura(xmlProvaStampa(QDateTime::currentDateTime()), attesaMs);
    if (s.ok) {
        annota(QStringLiteral("PROVA STAMPA riuscita"));
        return {true};
    }
    annota(QStringLiteral("PROVA STAMPA non riuscita: ") + s.errore);
    if (!s.esitoIgnoto)
        return {false, s.errore};
    // Nessuna risposta: se le letture rispondono il collegamento c'è, è la stampa che è bloccata.
    // Succede quando il registratore è in modo "FPU RS232": prende ordini solo dalla seriale.
    const auto stato = invia(xmlComando(QStringLiteral("queryPrinterStatus")), kAttesaComando);
    if (!stato.ok)
        return {false, s.errore};
    return {false, QStringLiteral(
                       "Il registratore è collegato (risponde alle letture) ma non ha eseguito la stampa "
                       "entro %1 secondi.\n\nSe sul display c'è \"FPU RS232\", il registratore accetta stampe "
                       "solo dalla porta seriale (es. SystemApp): mettere MODO FPU su "
                       "\"Automatico\" perché stampi anche dalla rete.")
                       .arg(attesaMs / 1000)};
}

EsitoFiscale StampanteCustomXml::provaBarcode(int modo)
{
    annota(QStringLiteral("PROVA CODICE A BARRE %1 (non fiscale)").arg(modo));
    const auto s = inviaApertura(xmlProvaBarcode(modo, QStringLiteral("9912345678909")), kAttesaDocumento);
    if (s.ok)
        return {true};
    if (!s.esitoIgnoto && !rifiutoDelRegistratore(s.risposta.stato))
        invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando);
    EsitoFiscale e{false, s.errore};
    e.incerto = s.esitoIgnoto || rifiutoDelRegistratore(s.risposta.stato);   // inutile provare gli altri modi
    return e;
}

EsitoFiscale StampanteCustomXml::aperturaCassetto()
{
    const auto s = invia(xmlComando(QStringLiteral("openDrawer")), kAttesaComando);
    if (!s.ok)
        return {false, s.errore};
    return {true};
}

EsitoFiscale StampanteCustomXml::stampaNonFiscale(const QStringList& righe)
{
    const auto s = inviaApertura(xmlNonFiscale(righe), kAttesaDocumento);
    if (s.ok)
        return {true};
    // Rifiutato a metà: il documento gestionale resta aperto e bloccherebbe i successivi.
    if (!s.esitoIgnoto && s.risposta.valida && s.risposta.stato != 21 && s.risposta.stato != 48
        && s.risposta.stato != 75 && s.risposta.stato != 76)
        invia(xmlComando(QStringLiteral("resetPrinter")), kAttesaComando);
    return {false, s.errore};
}

} // namespace mdr
