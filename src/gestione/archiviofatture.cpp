#include "archiviofatture.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QList>
#include <QLocale>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QXmlStreamReader>
#include <functional>

namespace mdr {

namespace {

// --- p7m: BER minimale, quanto basta per trovare il contenuto firmato -----------------------

struct Tlv {
    int tag = -1;
    bool costruito = false;
    qsizetype inizio = 0;     // primo byte del contenuto
    qsizetype lunghezza = -1; // -1 = indefinita (fino a 00 00)
    qsizetype fine = 0;       // primo byte dopo l'elemento
};

bool leggiTlv(const QByteArray& d, qsizetype pos, qsizetype limite, Tlv& t);

// Fine di un contenuto a lunghezza indefinita: salta gli elementi fino a 00 00.
qsizetype fineIndefinita(const QByteArray& d, qsizetype pos, qsizetype limite)
{
    while (pos + 1 < limite) {
        if (d[pos] == 0 && d[pos + 1] == 0)
            return pos + 2;
        Tlv f;
        if (!leggiTlv(d, pos, limite, f))
            return -1;
        pos = f.fine;
    }
    return -1;
}

bool leggiTlv(const QByteArray& d, qsizetype pos, qsizetype limite, Tlv& t)
{
    if (pos + 2 > limite)
        return false;
    const auto b = static_cast<uchar>(d[pos]);
    t.tag = b & 0x1f;
    t.costruito = (b & 0x20) != 0;
    if (t.tag == 0x1f)   // tag lunghi: non servono per i p7m
        return false;
    t.tag = b & ~0x20;   // classe + numero, senza il bit "costruito"
    auto l = static_cast<uchar>(d[pos + 1]);
    qsizetype p = pos + 2;
    if (l == 0x80) {
        t.inizio = p;
        t.lunghezza = -1;
        t.fine = fineIndefinita(d, p, limite);
        return t.fine > 0;
    }
    qsizetype n = 0;
    if (l & 0x80) {
        const int byte = l & 0x7f;
        if (byte > 4 || p + byte > limite)
            return false;
        for (int i = 0; i < byte; ++i)
            n = (n << 8) | static_cast<uchar>(d[p++]);
    } else {
        n = l;
    }
    t.inizio = p;
    t.lunghezza = n;
    t.fine = p + n;
    return t.fine <= limite;
}

// Contenuto di un OCTET STRING, anche spezzato in pezzi (forma costruita).
QByteArray ottetti(const QByteArray& d, const Tlv& t)
{
    if (!t.costruito)
        return d.mid(t.inizio, t.lunghezza);
    QByteArray tutto;
    const qsizetype fine = t.lunghezza < 0 ? t.fine - 2 : t.fine;
    for (qsizetype p = t.inizio; p < fine;) {
        Tlv f;
        if (!leggiTlv(d, p, fine, f))
            break;
        if ((f.tag & 0x1f) == 0x04)
            tutto += ottetti(d, f);
        p = f.fine;
    }
    return tutto;
}

// Cerca l'OCTET STRING con la fattura in tutto l'albero.
QByteArray cercaFattura(const QByteArray& d, qsizetype da, qsizetype a, int profondita)
{
    if (profondita > 12)
        return {};
    for (qsizetype p = da; p < a;) {
        Tlv t;
        if (!leggiTlv(d, p, a, t))
            return {};
        if (t.tag == 0x04) {   // OCTET STRING (universale)
            const QByteArray c = ottetti(d, t);
            if (c.contains("FatturaElettronica"))
                return c;
        } else if (t.costruito) {
            const qsizetype fine = t.lunghezza < 0 ? t.fine - 2 : t.fine;
            const QByteArray c = cercaFattura(d, t.inizio, fine, profondita + 1);
            if (!c.isEmpty())
                return c;
        }
        p = t.fine;
    }
    return {};
}

// --- XML in un albero semplice ---------------------------------------------------------------

struct Nodo {
    QString nome;   // nome locale, senza prefisso
    QString testo;
    QList<Nodo> figli;

    const Nodo* figlio(const QString& n) const
    {
        for (const auto& f : figli)
            if (f.nome == n)
                return &f;
        return nullptr;
    }
    QList<const Nodo*> tutti(const QString& n) const
    {
        QList<const Nodo*> r;
        for (const auto& f : figli)
            if (f.nome == n)
                r << &f;
        return r;
    }
    // "A/B/C": testo del primo percorso che esiste, o ""
    QString v(const QString& percorso) const
    {
        const Nodo* n = this;
        for (const auto& parte : percorso.split(QLatin1Char('/'))) {
            n = n->figlio(parte);
            if (!n)
                return {};
        }
        return n->testo.trimmed();
    }
    const Nodo* trova(const QString& percorso) const
    {
        const Nodo* n = this;
        for (const auto& parte : percorso.split(QLatin1Char('/'))) {
            n = n->figlio(parte);
            if (!n)
                return nullptr;
        }
        return n;
    }
};

bool leggiAlbero(const QString& xml, Nodo& radice)
{
    QXmlStreamReader r(xml);
    QList<Nodo*> pila;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            if (pila.isEmpty()) {
                radice = Nodo{r.name().toString(), {}, {}};
                pila << &radice;
            } else {
                pila.last()->figli.append(Nodo{r.name().toString(), {}, {}});
                pila << &pila.last()->figli.last();
            }
        } else if (r.isCharacters() && !pila.isEmpty() && !r.isWhitespace()) {
            // Gli allegati in base64 possono essere enormi: non servono per mostrare la fattura
            if (pila.last()->nome != QLatin1String("Attachment"))
                pila.last()->testo += r.text();
        } else if (r.isEndElement() && !pila.isEmpty()) {
            pila.removeLast();
        }
    }
    return !r.hasError() && !radice.nome.isEmpty();
}

QString esc(const QString& s)
{
    return s.toHtmlEscaped();
}

QString importo(const QString& s)
{
    bool ok = false;
    const double v = s.toDouble(&ok);   // solo per mostrare: i numeri restano quelli dell'XML
    if (!ok)
        return esc(s);
    return QLocale(QLocale::Italian).toString(v, 'f', 2);
}

// Quantità e percentuali: virgola decimale, senza zeri inutili ("10.00" -> "10", "2.50" -> "2,5")
QString numero(const QString& s)
{
    bool ok = false;
    const double v = s.toDouble(&ok);
    return ok ? QLocale(QLocale::Italian).toString(v, 'g', 12) : esc(s);
}

QString modalitaPagamento(const QString& mp)
{
    static const QMap<QString, QString> m{
        {"MP01", "contanti"}, {"MP02", "assegno"}, {"MP03", "assegno circolare"}, {"MP05", "bonifico"},
        {"MP08", "carta di pagamento"}, {"MP09", "RID"}, {"MP12", "RIBA"}, {"MP19", "SEPA Direct Debit"},
        {"MP23", "PagoPA"}};
    return m.contains(mp) ? QStringLiteral("%1 (%2)").arg(m.value(mp), mp) : esc(mp);
}

QString data(const QString& s)
{
    const QStringList p = s.left(10).split(QLatin1Char('-'));
    return p.size() == 3 ? QStringLiteral("%1/%2/%3").arg(p[2], p[1], p[0]) : esc(s);
}

QString soggetto(const Nodo* s, const QString& titolo)
{
    if (!s)
        return {};
    const Nodo* a = s->trova(QStringLiteral("DatiAnagrafici"));
    QString nome = a ? a->v(QStringLiteral("Anagrafica/Denominazione")) : QString();
    if (nome.isEmpty() && a)
        nome = (a->v(QStringLiteral("Anagrafica/Nome")) + QLatin1Char(' ') + a->v(QStringLiteral("Anagrafica/Cognome"))).trimmed();
    QString h = QStringLiteral("<td style='vertical-align:top; padding-right:24px'><b>%1</b><br>%2").arg(titolo, esc(nome));
    if (a) {
        const QString piva = a->v(QStringLiteral("IdFiscaleIVA/IdCodice"));
        if (!piva.isEmpty())
            h += QStringLiteral("<br>P.IVA %1%2").arg(esc(a->v(QStringLiteral("IdFiscaleIVA/IdPaese"))), esc(piva));
        const QString cf = a->v(QStringLiteral("CodiceFiscale"));
        if (!cf.isEmpty())
            h += QStringLiteral("<br>C.F. %1").arg(esc(cf));
    }
    if (const Nodo* sede = s->trova(QStringLiteral("Sede"))) {
        h += QStringLiteral("<br>%1 %2").arg(esc(sede->v(QStringLiteral("Indirizzo"))), esc(sede->v(QStringLiteral("NumeroCivico"))));
        h += QStringLiteral("<br>%1 %2 (%3)").arg(esc(sede->v(QStringLiteral("CAP"))), esc(sede->v(QStringLiteral("Comune"))),
                                                  esc(sede->v(QStringLiteral("Provincia"))));
    }
    return h + QStringLiteral("</td>");
}

const QMap<QString, QString>& tipiDocumento()
{
    static const QMap<QString, QString> t{
        {"TD01", "Fattura"}, {"TD02", "Acconto/anticipo su fattura"}, {"TD03", "Acconto/anticipo su parcella"},
        {"TD04", "Nota di credito"}, {"TD05", "Nota di debito"}, {"TD06", "Parcella"},
        {"TD16", "Integrazione reverse charge interno"}, {"TD17", "Integrazione/autofattura servizi dall'estero"},
        {"TD18", "Integrazione acquisto beni intracomunitari"}, {"TD19", "Integrazione/autofattura beni ex art.17"},
        {"TD20", "Autofattura/regolarizzazione"}, {"TD24", "Fattura differita"}, {"TD25", "Fattura differita (triangolare)"},
        {"TD26", "Cessione beni ammortizzabili"}, {"TD27", "Autoconsumo/cessione gratuita"}};
    return t;
}

} // namespace

QByteArray xmlDaP7m(const QByteArray& p7m)
{
    QByteArray d = p7m;
    // Alcuni .p7m sono il DER in base64 (testo che comincia con "MII")
    if (d.trimmed().startsWith("MII")) {
        const auto decodificato = QByteArray::fromBase64(d.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
        if (!decodificato.isEmpty())
            d = decodificato;
    }
    QByteArray xml = cercaFattura(d, 0, d.size(), 0);
    if (!xml.isEmpty())
        return xml;
    // Ultima prova: XML in chiaro dentro il file (p7m non standard)
    const qsizetype i = d.indexOf("<?xml");
    const qsizetype j = d.lastIndexOf("FatturaElettronica>");
    if (i >= 0 && j > i)
        return d.mid(i, j - i + int(qstrlen("FatturaElettronica>")));
    return {};
}

QString testoXml(const QByteArray& dati)
{
    QByteArray d = dati;
    QString encoding;
    if (d.startsWith("\xEF\xBB\xBF")) {
        d.remove(0, 3);
        encoding = QStringLiteral("utf-8");
    } else if (d.startsWith("\xFF\xFE") || d.startsWith("\xFE\xFF")) {
        auto dec = QStringDecoder(QStringDecoder::Utf16);
        QString s = dec(d);
        d = s.toUtf8();
        encoding = QStringLiteral("utf-8");
    }
    static const QRegularExpression dichiarazione(QStringLiteral(R"(^\s*<\?xml[^>]*\?>)"));
    static const QRegularExpression enc(QStringLiteral(R"(encoding\s*=\s*["']([^"']+)["'])"),
                                        QRegularExpression::CaseInsensitiveOption);
    const QString inizio = QString::fromLatin1(d.left(200));
    if (encoding.isEmpty()) {
        const auto m = enc.match(inizio.section(QStringLiteral("?>"), 0, 0));
        encoding = m.hasMatch() ? m.captured(1).toLower() : QStringLiteral("utf-8");
    }
    QString testo;
    if (encoding.contains(QLatin1String("8859")) || encoding.contains(QLatin1String("1252"))
        || encoding.contains(QLatin1String("latin"))) {
        testo = QString::fromLatin1(d);
    } else {
        auto dec = QStringDecoder(QStringDecoder::Utf8);
        testo = dec(d);
        if (dec.hasError())   // dichiarato UTF-8 ma non lo è (succede): Latin-1
            testo = QString::fromLatin1(d);
    }
    testo.remove(dichiarazione);
    testo = testo.trimmed();
    return testo.startsWith(QLatin1Char('<')) ? testo : QString();
}

QString xmlFatturaDaFile(const QString& nomeFile, const QByteArray& dati)
{
    QByteArray d = dati;
    if (nomeFile.endsWith(QLatin1String(".p7m"), Qt::CaseInsensitive))
        d = xmlDaP7m(dati);
    if (!d.contains("FatturaElettronica"))
        return {};
    return testoXml(d);
}

QStringList fileFatture(const QString& cartella)
{
    QStringList r;
    QDirIterator it(cartella, {QStringLiteral("*.xml"), QStringLiteral("*.p7m"), QStringLiteral("*.XML"),
                               QStringLiteral("*.P7M")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        r << it.next();
    r.removeDuplicates();
    r.sort(Qt::CaseInsensitive);
    return r;
}

QString fatturaHtml(const QString& xml)
{
    Nodo f;
    if (!leggiAlbero(xml, f) || f.nome != QLatin1String("FatturaElettronica"))
        return QStringLiteral("<p>Il documento non è una fattura elettronica leggibile.</p>");
    const Nodo* h = f.figlio(QStringLiteral("FatturaElettronicaHeader"));
    QString out = QStringLiteral("<html><body style='font-family:\"Segoe UI\",Arial,sans-serif; font-size:10pt'>");
    out += QStringLiteral("<table width='100%'><tr>");
    if (h) {
        out += soggetto(h->figlio(QStringLiteral("CedentePrestatore")), QStringLiteral("Fornitore (cedente)"));
        out += soggetto(h->figlio(QStringLiteral("CessionarioCommittente")), QStringLiteral("Cliente (cessionario)"));
    }
    out += QStringLiteral("</tr></table>");

    for (const Nodo* b : f.tutti(QStringLiteral("FatturaElettronicaBody"))) {
        const Nodo* dg = b->trova(QStringLiteral("DatiGenerali/DatiGeneraliDocumento"));
        if (dg) {
            const QString tipo = dg->v(QStringLiteral("TipoDocumento"));
            out += QStringLiteral("<h3>%1 n. %2 del %3</h3>")
                       .arg(esc(tipiDocumento().value(tipo, tipo)), esc(dg->v(QStringLiteral("Numero"))),
                            data(dg->v(QStringLiteral("Data"))));
            for (const Nodo* c : dg->tutti(QStringLiteral("Causale")))
                out += QStringLiteral("<p><i>%1</i></p>").arg(esc(c->testo.trimmed()));
        }
        out += QStringLiteral("<table width='100%' cellspacing='0' cellpadding='3' border='1' style='border-collapse:collapse'>"
                              "<tr style='background:#eee'><th>Descrizione</th><th>Q.tà</th><th>Prezzo</th>"
                              "<th>Sconto</th><th>Totale</th><th>IVA %</th></tr>");
        if (const Nodo* bs = b->figlio(QStringLiteral("DatiBeniServizi"))) {
            for (const Nodo* l : bs->tutti(QStringLiteral("DettaglioLinee"))) {
                QString sconto;
                for (const Nodo* s : l->tutti(QStringLiteral("ScontoMaggiorazione")))
                    sconto += (s->v(QStringLiteral("Tipo")) == QLatin1String("MG") ? QStringLiteral("+") : QStringLiteral("-"))
                              + (s->v(QStringLiteral("Percentuale")).isEmpty() ? importo(s->v(QStringLiteral("Importo")))
                                                                                : numero(s->v(QStringLiteral("Percentuale"))) + QLatin1Char('%'))
                              + QLatin1Char(' ');
                QString iva = importo(l->v(QStringLiteral("AliquotaIVA")));
                if (!l->v(QStringLiteral("Natura")).isEmpty())
                    iva += QStringLiteral(" (%1)").arg(esc(l->v(QStringLiteral("Natura"))));
                out += QStringLiteral("<tr><td>%1</td><td align='right'>%2 %3</td><td align='right'>%4</td><td>%5</td>"
                                      "<td align='right'>%6</td><td align='right'>%7</td></tr>")
                           .arg(esc(l->v(QStringLiteral("Descrizione"))), numero(l->v(QStringLiteral("Quantita"))),
                                esc(l->v(QStringLiteral("UnitaMisura"))), importo(l->v(QStringLiteral("PrezzoUnitario"))),
                                esc(sconto.trimmed()), importo(l->v(QStringLiteral("PrezzoTotale"))), iva);
            }
            out += QStringLiteral("</table><h4>Riepilogo IVA</h4>"
                                  "<table cellspacing='0' cellpadding='3' border='1' style='border-collapse:collapse'>"
                                  "<tr style='background:#eee'><th>Aliquota</th><th>Imponibile</th><th>Imposta</th><th>Esigibilità</th></tr>");
            for (const Nodo* r : bs->tutti(QStringLiteral("DatiRiepilogo"))) {
                QString aliquota = importo(r->v(QStringLiteral("AliquotaIVA"))) + QLatin1Char('%');
                if (!r->v(QStringLiteral("Natura")).isEmpty())
                    aliquota += QStringLiteral(" %1").arg(esc(r->v(QStringLiteral("Natura"))));
                out += QStringLiteral("<tr><td>%1</td><td align='right'>%2</td><td align='right'>%3</td><td>%4</td></tr>")
                           .arg(aliquota, importo(r->v(QStringLiteral("ImponibileImporto"))),
                                importo(r->v(QStringLiteral("Imposta"))), esc(r->v(QStringLiteral("EsigibilitaIVA"))));
            }
        }
        out += QStringLiteral("</table>");
        if (dg && !dg->v(QStringLiteral("ImportoTotaleDocumento")).isEmpty())
            out += QStringLiteral("<h3 style='text-align:right'>Totale documento: %1 %2</h3>")
                       .arg(esc(dg->v(QStringLiteral("Divisa"))), importo(dg->v(QStringLiteral("ImportoTotaleDocumento"))));
        if (const Nodo* p = b->trova(QStringLiteral("DatiPagamento"))) {
            for (const Nodo* d : p->tutti(QStringLiteral("DettaglioPagamento"))) {
                QString riga = QStringLiteral("Pagamento %1: %2").arg(modalitaPagamento(d->v(QStringLiteral("ModalitaPagamento"))),
                                                                     importo(d->v(QStringLiteral("ImportoPagamento"))));
                if (!d->v(QStringLiteral("DataScadenzaPagamento")).isEmpty())
                    riga += QStringLiteral(", scadenza %1").arg(data(d->v(QStringLiteral("DataScadenzaPagamento"))));
                if (!d->v(QStringLiteral("IBAN")).isEmpty())
                    riga += QStringLiteral(", IBAN %1").arg(esc(d->v(QStringLiteral("IBAN"))));
                out += QStringLiteral("<p>%1</p>").arg(riga);
            }
        }
        const auto allegati = b->tutti(QStringLiteral("Allegati"));
        if (!allegati.isEmpty()) {
            QStringList nomi;
            for (const Nodo* a : allegati)
                nomi << esc(a->v(QStringLiteral("NomeAttachment")));
            out += QStringLiteral("<p>Allegati nel file XML: %1</p>").arg(nomi.join(QStringLiteral(", ")));
        }
    }
    out += QStringLiteral("<p style='color:#666; font-size:8pt'>Copia di cortesia generata dal file della fattura "
                          "elettronica. L'originale è il file XML consegnato dallo SDI.</p></body></html>");
    return out;
}

} // namespace mdr
