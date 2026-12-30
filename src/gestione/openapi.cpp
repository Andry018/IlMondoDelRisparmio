#include "openapi.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

namespace mdr {

namespace {

constexpr int kAttesaMs = 30000;
constexpr int kAnnoSecondi = 365 * 24 * 3600;   // il massimo che Openapi concede a un token

QString dominio(const QUrl& url)
{
    QString d = url.host();
    if (url.port() > 0)
        d += QStringLiteral(":%1").arg(url.port());
    return d;
}

// Gli indirizzi di Openapi sono solo dominio: il percorso si aggiunge così com'è.
QUrl conPercorso(const QUrl& base, const QString& percorso)
{
    QUrl u = base;
    u.setPath(percorso);
    return u;
}

} // namespace

IndirizziOpenapi indirizziOpenapi(bool produzione)
{
    if (produzione)
        return {QUrl(QStringLiteral("https://oauth.openapi.com")), QUrl(QStringLiteral("https://invoice.openapi.com"))};
    return {QUrl(QStringLiteral("https://test.oauth.openapi.com")), QUrl(QStringLiteral("https://test.invoice.openapi.com"))};
}

QStringList scopeFatture(const QUrl& fatture)
{
    const QString d = dominio(fatture);
    return {QStringLiteral("POST:%1/IT-invoices").arg(d), QStringLiteral("POST:%1/IT-invoices_validate").arg(d),
            QStringLiteral("GET:%1/IT-invoices").arg(d)};
}

QStringList scopeConfigurazione(const QUrl& fatture)
{
    const QString d = dominio(fatture);
    return {QStringLiteral("GET:%1/IT-configurations").arg(d), QStringLiteral("POST:%1/IT-configurations").arg(d),
            QStringLiteral("PATCH:%1/IT-configurations").arg(d)};
}

CollegamentoOpenapi::CollegamentoOpenapi(const IndirizziOpenapi& indirizzi, QObject* parent)
    : QObject(parent)
    , m_rete(new QNetworkAccessManager(this))
    , m_indirizzi(indirizzi)
{
}

QString CollegamentoOpenapi::messaggioErrore(int stato, const QByteArray& corpo)
{
    QString testo;
    const auto j = QJsonDocument::fromJson(corpo).object();
    for (const char* campo : {"message", "error_description", "error"}) {
        const auto v = j.value(QLatin1String(campo));
        if (v.isString() && !v.toString().trimmed().isEmpty()) {
            testo = v.toString().trimmed();
            break;
        }
    }
    if (testo.isEmpty())
        testo = QString::fromUtf8(corpo.left(300)).trimmed();
    if (stato == 0)
        return QStringLiteral("Openapi non raggiungibile: controllare la connessione a Internet di questo PC");
    return testo.isEmpty() ? QStringLiteral("HTTP %1").arg(stato) : QStringLiteral("%1 (HTTP %2)").arg(testo).arg(stato);
}

QByteArray CollegamentoOpenapi::basic() const
{
    return "Basic " + (m_email.trimmed() + QLatin1Char(':') + m_apiKey.trimmed()).toUtf8().toBase64();
}

void CollegamentoOpenapi::invia(const QByteArray& metodo, const QUrl& url, const QByteArray& autorizzazione,
                                const QJsonObject* corpo, std::function<void(const Risposta&)> poi)
{
    QNetworkRequest req(url);
    req.setTransferTimeout(kAttesaMs);
    req.setRawHeader("Authorization", autorizzazione);
    req.setRawHeader("Accept", "application/json");
    QByteArray dati;
    if (corpo) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
        dati = QJsonDocument(*corpo).toJson(QJsonDocument::Compact);
    }
    auto* reply = m_rete->sendCustomRequest(req, metodo, dati);
    connect(reply, &QNetworkReply::finished, this, [reply, poi = std::move(poi)] {
        reply->deleteLater();
        Risposta r;
        r.stato = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r.corpo = reply->readAll();
        r.json = QJsonDocument::fromJson(r.corpo).object();
        // Openapi risponde 200 anche con {"success": false} in qualche caso
        if (r.ok() && r.json.contains(QLatin1String("success")) && !r.json.value(QLatin1String("success")).toBool())
            r.stato = 400;
        if (!r.ok())
            r.errore = messaggioErrore(r.stato, r.corpo);
        poi(r);
    });
}

void CollegamentoOpenapi::creaToken(const QString& nome, const QStringList& scope, int durataSecondi,
                                    std::function<void(const Risposta&)> poi)
{
    const QJsonObject corpo{{"name", nome}, {"scopes", QJsonArray::fromStringList(scope)}, {"ttl", durataSecondi}};
    invia("POST", conPercorso(m_indirizzi.oauth, QStringLiteral("/tokens")), basic(), &corpo, std::move(poi));
}

void CollegamentoOpenapi::accedi(const QString& email, const QString& apiKey, const AziendaOpenapi& azienda,
                                 Fatto fatto)
{
    m_email = email;
    m_apiKey = apiKey;
    m_azienda = azienda;
    auto finisci = [this, fatto](EsitoOpenapi e) {
        m_apiKey.clear();   // non serve più: non resta in memoria
        fatto(e);
    };

    emit passo(QStringLiteral("Controllo dell'account Openapi…"));
    invia("GET", conPercorso(m_indirizzi.oauth, QStringLiteral("/credit")), basic(), nullptr,
          [this, finisci](const Risposta& w) {
        EsitoOpenapi esito;
        if (w.stato == 401 || w.stato == 403) {
            esito.errore = QStringLiteral("Email o APIKey non accettate da Openapi. Attenzione: l'APIKey di prova "
                                          "(sandbox) e quella di produzione sono diverse, e vanno con l'ambiente scelto.");
            finisci(esito);
            return;
        }
        if (!w.ok()) {
            esito.errore = w.errore;
            finisci(esito);
            return;
        }
        const auto credito = w.json.value(QLatin1String("data")).toObject().value(QLatin1String("credit"));
        if (credito.isDouble())
            esito.creditoCentesimi = qRound64(credito.toDouble() * 100);

        emit passo(QStringLiteral("Creazione del token per le fatture…"));
        creaToken(QStringLiteral("Mondo del Risparmio - fatture"), scopeFatture(m_indirizzi.fatture), kAnnoSecondi,
                  [this, finisci, esito](const Risposta& t) mutable {
            const auto dati = t.json.value(QLatin1String("data")).toObject();
            if (!t.ok() || dati.value(QLatin1String("token")).toString().isEmpty()) {
                esito.errore = QStringLiteral("Openapi non ha creato il token: %1")
                                   .arg(t.ok() ? QStringLiteral("risposta senza token") : t.errore);
                finisci(esito);
                return;
            }
            esito.token = dati.value(QLatin1String("token")).toString();
            esito.scadenza = QDateTime::fromString(dati.value(QLatin1String("expireAt")).toString(), Qt::ISODate);

            emit passo(QStringLiteral("Controllo dell'azienda su Openapi…"));
            creaToken(QStringLiteral("Mondo del Risparmio - configurazione"), scopeConfigurazione(m_indirizzi.fatture),
                      900, [this, finisci, esito](const Risposta& c) mutable {
                const QString temporaneo = c.json.value(QLatin1String("data")).toObject().value(QLatin1String("token")).toString();
                auto dopoConfigurazione = [this, finisci, esito, temporaneo](const QString& avviso) mutable {
                    if (!avviso.isEmpty())
                        esito.avvisi << avviso;
                    // Il token temporaneo non serve più: lo si cancella (se non riesce, scade da solo)
                    if (!temporaneo.isEmpty())
                        invia("DELETE", conPercorso(m_indirizzi.oauth, QStringLiteral("/tokens/") + temporaneo), basic(),
                              nullptr, [](const Risposta&) {});
                    emit passo(QStringLiteral("Prova del token…"));
                    prova(esito.token, m_azienda.partitaIva,
                          [finisci, esito](const QString& errore, const QString& avvisoProva) mutable {
                        if (!errore.isEmpty())
                            esito.errore = errore;
                        else if (!avvisoProva.isEmpty() && !esito.avvisi.contains(avvisoProva))
                            esito.avvisi << avvisoProva;
                        esito.ok = errore.isEmpty();
                        finisci(esito);
                    });
                };
                if (!c.ok() || temporaneo.isEmpty()) {
                    dopoConfigurazione(QStringLiteral("Non è stato possibile controllare l'azienda su Openapi (%1): "
                                                      "verificarla dalla console di Openapi.")
                                           .arg(c.ok() ? QStringLiteral("token non creato") : c.errore));
                    return;
                }
                configuraAzienda(temporaneo, dopoConfigurazione);
            });
        });
    });
}

void CollegamentoOpenapi::configuraAzienda(const QString& tokenTemporaneo, std::function<void(const QString&)> poi)
{
    const QByteArray bearer = "Bearer " + tokenTemporaneo.toUtf8();
    const QString piva = m_azienda.partitaIva;
    invia("GET", conPercorso(m_indirizzi.fatture, QStringLiteral("/IT-configurations/") + piva), bearer, nullptr,
          [this, bearer, piva, poi](const Risposta& r) {
        if (r.ok()) {
            const auto dati = r.json.value(QLatin1String("data")).toObject();
            const bool clienti = dati.value(QLatin1String("customer_invoice")).toBool();
            const bool fornitori = dati.value(QLatin1String("supplier_invoice")).toBool();
            if (clienti && (fornitori || !m_azienda.passive)) {
                poi({});
                return;
            }
            emit passo(QStringLiteral("Attivazione delle fatture sull'azienda…"));
            const QJsonObject modifica{{"customer_invoice", true}, {"supplier_invoice", fornitori || m_azienda.passive}};
            invia("PATCH", conPercorso(m_indirizzi.fatture, QStringLiteral("/IT-configurations/") + piva), bearer, &modifica,
                  [poi](const Risposta& p) {
                poi(p.ok() ? QString()
                           : QStringLiteral("Le fatture non sono state attivate sull'azienda in Openapi: %1").arg(p.errore));
            });
            return;
        }
        if (r.stato != 404) {
            poi(QStringLiteral("Azienda su Openapi non verificata: %1").arg(r.errore));
            return;
        }
        emit passo(QStringLiteral("Registrazione dell'azienda su Openapi…"));
        const QJsonObject nuova{{"fiscal_id", piva}, {"name", m_azienda.ragioneSociale}, {"email", m_azienda.email},
                                {"customer_invoice", true}, {"supplier_invoice", m_azienda.passive}};
        invia("POST", conPercorso(m_indirizzi.fatture, QStringLiteral("/IT-configurations")), bearer, &nuova,
              [poi](const Risposta& p) {
            poi(p.ok() ? QString()
                       : QStringLiteral("Azienda non registrata su Openapi: %1. Completarla dalla console di Openapi.")
                             .arg(p.errore));
        });
    });
}

void CollegamentoOpenapi::prova(const QString& token, const QString& partitaIva,
                                std::function<void(const QString&, const QString&)> poi)
{
    QUrl url = conPercorso(m_indirizzi.fatture, QStringLiteral("/IT-invoices"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("1"));
    if (!partitaIva.isEmpty())
        q.addQueryItem(QStringLiteral("fiscal_id"), partitaIva);
    url.setQuery(q);
    invia("GET", url, "Bearer " + token.toUtf8(), nullptr, [poi](const Risposta& r) {
        if (r.ok())
            poi({}, {});
        else if (r.stato == 401)
            poi(QStringLiteral("Openapi non accetta il token (scaduto, revocato o copiato male)"), {});
        else if (r.stato == 403)
            poi(QStringLiteral("Il token non ha i permessi per le fatture: crearlo con i permessi "
                               "IT-invoices e IT-invoices_validate"), {});
        else if (r.stato == 404)
            poi({}, QStringLiteral("La partita IVA del negozio non risulta registrata su Openapi: le fatture "
                                   "non partiranno finché l'azienda non è configurata."));
        else
            poi(r.errore, {});
    });
}

void CollegamentoOpenapi::provaToken(const QString& token, const QString& partitaIva, Fatto fatto)
{
    emit passo(QStringLiteral("Prova del token…"));
    prova(token.trimmed(), partitaIva, [token, fatto](const QString& errore, const QString& avviso) {
        EsitoOpenapi e;
        e.ok = errore.isEmpty();
        e.errore = errore;
        e.token = token.trimmed();
        if (!avviso.isEmpty())
            e.avvisi << avviso;
        fatto(e);
    });
}

RiepilogoConsumi riepilogoConsumi(const QJsonObject& consumi)
{
    RiepilogoConsumi r;
    if (const auto credito = consumi.value(QLatin1String("credito")); credito.isDouble())
        r.creditoCentesimi = qRound64(credito.toDouble() * 100);
    const auto contatori = consumi.value(QLatin1String("contatori")).toObject();
    bool limiteNoto = false;
    int compresi = 0;
    for (auto it = contatori.begin(); it != contatori.end(); ++it) {
        const auto c = it.value().toObject();
        const int fatte = c.value(QLatin1String("counter")).toInt();
        r.richieste += fatte;
        r.pagate += c.value(QLatin1String("paid")).toInt();
        // Invio di una fattura: "POST:invoice.openapi.com/IT-invoices" (anche test.invoice...)
        if (it.key().startsWith(QLatin1String("POST:")) && it.key().endsWith(QLatin1String("/IT-invoices"))) {
            r.invii += fatte;
            if (const auto limite = c.value(QLatin1String("limit")); limite.isDouble()) {
                limiteNoto = true;
                compresi += limite.toInt();
            }
        }
    }
    if (limiteNoto)
        r.inviiCompresi = compresi;
    return r;
}

} // namespace mdr
