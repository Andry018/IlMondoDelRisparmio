// Driver del registratore Custom (protocollo XML): richieste generate, lettura delle risposte,
// ripresa dopo una risposta persa, totali della chiusura. Il registratore è finto.
#include "fiscal/customxml.h"
#include "locale/operazionicassa.h"

#include <QFile>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <functional>

using namespace mdr;

namespace {

QByteArray risposta(const QString& addInfo, bool successo = true, int stato = 0)
{
    return QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                          "<response success=\"%1\" status=\"%2\"><addInfo>%3</addInfo></response>")
        .arg(successo ? QStringLiteral("true") : QStringLiteral("false"))
        .arg(stato)
        .arg(addInfo)
        .toUtf8();
}

QByteArray info(int chiusure)
{
    return QStringLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?><infoResp success=\"true\" status=\"0\">"
                          "<serialNumber>STMTE000123</serialNumber><fiscalized>SI</fiscalized>"
                          "<fpuState>IN SERVIZIO</fpuState><zSetNumber>%1</zSetNumber></infoResp>")
        .arg(chiusure)
        .toUtf8();
}

QByteArray ultimo(int numero, const QString& totale)
{
    return risposta(QStringLiteral("<getVatTotalsOnDemand vatgroup=\"0\" doctype=\"0\"><lastDocument>"
                                   "<number>%1</number><dateTime>2026-10-13T10:00:00</dateTime>"
                                   "<total>%2</total><flagDocCanc>0</flagDocCanc></lastDocument>"
                                   "</getVatTotalsOnDemand>")
                        .arg(numero)
                        .arg(totale));
}

// Registratore finto: per ogni richiesta chiama la funzione di risposta e ricorda la richiesta.
class TrasportoFinto : public TrasportoRt {
public:
    using Risponditore = std::function<RispostaTrasporto(const QByteArray&)>;
    explicit TrasportoFinto(QList<QByteArray>& richieste, Risponditore r)
        : m_richieste(richieste)
        , m_risponditore(std::move(r))
    {
    }
    RispostaTrasporto invia(const QByteArray& xml, int) override
    {
        m_richieste << xml;
        return m_risponditore(xml);
    }

private:
    QList<QByteArray>& m_richieste;
    Risponditore m_risponditore;
};

RispostaTrasporto ok(const QByteArray& corpo)
{
    RispostaTrasporto r;
    r.ricevuta = true;
    r.corpo = corpo;
    return r;
}

Carrello carrelloDiProva()
{
    Carrello c;
    RigaCarrello pane{QUuid::createUuid(), QStringLiteral("Pane"), QStringLiteral("1"), {2200, {}},
                      Quantita::pezzi(1), Money::fromCents(350), {}};
    RigaCarrello caffe{QUuid::createUuid(), QStringLiteral("Caffè & latte"), QStringLiteral("2"), {1000, {}},
                       Quantita::pezzi(3), Money::fromCents(120), {}};
    RigaCarrello mele{QUuid::createUuid(), QStringLiteral("Mele"), QStringLiteral("3"), {400, {}},
                      Quantita::fromMillesimi(350), Money::fromCents(200), Money::fromCents(10)};
    c.aggiungiRiga(pane);
    c.aggiungiRiga(caffe);
    c.aggiungiRiga(mele);
    c.aggiungiPagamento({TipoPagamento::Contanti, Money::fromCents(1000)});
    return c;   // 3,50 + 3,60 + 0,70 - 0,10 = 7,70
}

} // namespace

class TestCustom : public QObject {
    Q_OBJECT

private slots:
    void configurazione()
    {
        const auto c = ConfigurazioneCustom::daTesto(QStringLiteral("contanti=1; carta=5, bancomat=6 ignota=3"),
                                                     QStringLiteral("2200=1;10=2; n4=7; 400=x"));
        QCOMPARE(c.pagamenti.value(TipoPagamento::Contanti), 1);
        QCOMPARE(c.pagamenti.value(TipoPagamento::Carta), 5);
        QCOMPARE(c.pagamenti.value(TipoPagamento::Bancomat), 6);
        QCOMPARE(c.pagamenti.value(TipoPagamento::Satispay), 8);   // predefinito
        // Predefiniti: righe della tabella (520) della K3-F del negozio, senza index. 0 la K3-F lo rifiuta.
        const auto p = ConfigurazioneCustom::predefinita();
        QCOMPARE(p.testoPagamenti(), QStringLiteral("contanti=1; carta=3; bancomat=3; satispay=8; buonopasto=5; nonriscosso=6"));

        // paymentType 1-30 (manuale pag. 99): 0 e valori sbagliati si ignorano (resta il predefinito);
        // un "/n" finale (index, salvato dal 16/12/2026) non esiste nel protocollo Custom e si scarta
        const auto i = ConfigurazioneCustom::daTesto(
            QStringLiteral("contanti=0; carta=2/1; bancomat=31; satispay=2; buonopasto=x; nonriscosso=4"), {});
        QCOMPARE(i.pagamenti.value(TipoPagamento::Contanti), 1);
        QCOMPARE(i.pagamenti.value(TipoPagamento::Carta), 2);
        QCOMPARE(i.pagamenti.value(TipoPagamento::Bancomat), 3);
        QCOMPARE(i.pagamenti.value(TipoPagamento::Satispay), 2);
        QCOMPARE(i.pagamenti.value(TipoPagamento::BuonoPasto), 5);
        QCOMPARE(i.testoPagamenti(), QStringLiteral("contanti=1; carta=2; bancomat=3; satispay=2; buonopasto=5; nonriscosso=4"));
        QCOMPARE(ConfigurazioneCustom::daTesto(i.testoPagamenti(), {}).pagamenti, i.pagamenti);
        QCOMPARE(c.aliquote.value(QStringLiteral("2200")), 1);
        QCOMPARE(c.aliquote.value(QStringLiteral("1000")), 2);
        QCOMPARE(c.aliquote.value(QStringLiteral("N4")), 7);
        QVERIFY(!c.aliquote.contains(QStringLiteral("400")));
        QCOMPARE(ConfigurazioneCustom::daTesto({}, c.testoAliquote()).aliquote, c.aliquote);
        QCOMPARE(ConfigurazioneCustom::daTesto(c.testoPagamenti(), {}).pagamenti, c.pagamenti);
    }

    void scontrino()
    {
        auto conf = ConfigurazioneCustom::daTesto({}, QStringLiteral("1000=2"));
        const QString xml = QString::fromUtf8(xmlScontrino(carrelloDiProva(), conf));
        QVERIFY2(xml.contains(QStringLiteral("<printerFiscalReceipt>")), qPrintable(xml));
        QVERIFY(xml.contains(QStringLiteral("<beginFiscalReceipt></beginFiscalReceipt>")));
        // Un pezzo: prezzo e reparto.
        QVERIFY2(xml.contains(QStringLiteral(
                     "<printRecItem description=\"Pane\" unitPrice=\"350\" department=\"1\"></printRecItem>")),
                 qPrintable(xml));
        // Più pezzi con l'IVA associata: quantità vera; accenti tolti, & codificato.
        QVERIFY2(xml.contains(QStringLiteral("<printRecItem description=\"Caffe &amp; latte\" unitPrice=\"120\" "
                                             "department=\"2\" idVat=\"2\" quantity=\"3\"></printRecItem>")),
                 qPrintable(xml));
        // A peso senza idVat: riga descrittiva e prezzo della riga, poi lo sconto.
        QVERIFY(xml.contains(QStringLiteral("message=\"0,350 x 2,00\"")));
        QVERIFY(xml.contains(QStringLiteral(
            "<printRecItem description=\"Mele\" unitPrice=\"70\" department=\"3\"></printRecItem>")));
        QVERIFY(xml.contains(QStringLiteral("<printRecItemAdjustment adjustmentType=\"3\" description=\"SCONTO\" "
                                            "amount=\"10\" department=\"3\"></printRecItemAdjustment>")));
        QVERIFY(xml.contains(QStringLiteral(
            "<printRecTotal description=\"CONTANTI\" payment=\"1000\" paymentType=\"1\"></printRecTotal>")));
        QVERIFY(xml.indexOf(QStringLiteral("printRecTotal")) < xml.indexOf(QStringLiteral("<endFiscalReceiptCut></endFiscalReceiptCut>")));
        QVERIFY(!xml.contains(QStringLiteral("<endFiscalReceipt>")));   // senza taglio la K3-F non finisce il documento
        QVERIFY(xml.trimmed().endsWith(QStringLiteral("</printerFiscalReceipt>")));
    }

    void scontrino_codice_fiscale()
    {
        const auto conf = ConfigurazioneCustom::daTesto({}, {});
        QVERIFY(!QString::fromUtf8(xmlScontrino(carrelloDiProva(), conf)).contains(QStringLiteral("fixedLines")));

        auto c = carrelloDiProva();
        c.impostaCodiceFiscale(QStringLiteral("RSSMRA80A01H501U"));
        const QString xml = QString::fromUtf8(xmlScontrino(c, conf));
        const QString riga = QStringLiteral("<fixedLines description=\"RSSMRA80A01H501U\" pitch=\"B\"></fixedLines>");
        QVERIFY2(xml.contains(riga), qPrintable(xml));
        // Dopo le righe, prima dei pagamenti
        QVERIFY(xml.lastIndexOf(QStringLiteral("printRecItem")) < xml.indexOf(riga));
        QVERIFY(xml.indexOf(riga) < xml.indexOf(QStringLiteral("printRecTotal")));
    }

    void scontrino_lotteria()
    {
        const auto conf = ConfigurazioneCustom::daTesto({}, {});
        const auto xmlDi = [&](TipoPagamento tipo, bool cf = false) {
            auto c = carrelloDiProva();
            c.impostaCodiceLotteria(QStringLiteral("AB12CD34"));
            if (cf)
                c.impostaCodiceFiscale(QStringLiteral("RSSMRA80A01H501U"));
            const Money manca = c.residuo();
            if (manca > Money())
                c.aggiungiPagamento({tipo, manca});
            return QString::fromUtf8(xmlScontrino(c, conf));
        };
        Carrello carta;
        for (const auto& r : carrelloDiProva().righe())
            carta.aggiungiRiga(r);
        carta.impostaCodiceLotteria(QStringLiteral("AB12CD34"));
        carta.aggiungiPagamento({TipoPagamento::Carta, carta.totale()});
        const QString xml = QString::fromUtf8(xmlScontrino(carta, conf));
        const auto dove = xml.indexOf(QStringLiteral("<setLotteryCode code=\"AB12CD34\"></setLotteryCode>"));
        QVERIFY2(dove > xml.indexOf(QStringLiteral("beginFiscalReceipt")), qPrintable(xml));
        QVERIFY(dove < xml.indexOf(QStringLiteral("printRecItem")));
        // In contanti, o col codice fiscale, il codice non parte
        QVERIFY(!xmlDi(TipoPagamento::Contanti).contains(QStringLiteral("Lottery")));
        QVERIFY(!xmlDi(TipoPagamento::Carta, true).contains(QStringLiteral("Lottery")));
    }

    // La mattina del primo giorno: fondo cassa prima di ogni vendita, archivio nuovo
    void fondo_prima_della_prima_vendita()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(7, QStringLiteral("12.00")));
            if (xml.contains("queryPrinterStatus"))
                return ok(risposta(QStringLiteral("<printerStatus>00000</printerStatus>")));
            return ok(risposta(QStringLiteral("<dateTime>2026-10-13T10:15:00</dateTime><nClose>0042</nClose><fiscalDoc>0008</fiscalDoc>")));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        ArchivioLocale db(QStringLiteral(":memory:"));
        QVERIFY(db.apri());
        OperazioniCassa op(db, rt, QStringLiteral("CASSA1"));
        QString errore;
        QVERIFY2(op.registraMovimento(QStringLiteral("fondo"), Money::fromCents(10000), {}, &errore), qPrintable(errore));
        const auto c = carrelloDiProva();
        QVERIFY(op.vendi(c).ok);
        QCOMPARE(op.riepilogo().azzeramento, 42);
        QCOMPARE(op.riepilogo().vendite, 1);
        QCOMPARE(op.riepilogo().fondi.cents(), 10000);
    }

    void reso_annullo_xml()
    {
        const RiferimentoDocumento proprio{QStringLiteral("STMTE000123"), QDate(2026, 10, 9), 41, 7};
        Carrello c;
        c.aggiungiRiga({QUuid::createUuid(), QStringLiteral("Pane"), QStringLiteral("1"), {2200, {}},
                        Quantita::pezzi(1), Money::fromCents(350), {}});
        const auto conf = ConfigurazioneCustom::predefinita();

        const QString verifica = QString::fromUtf8(xmlReso(c, proprio, QStringLiteral("STMTE000123"), conf, true));
        QVERIFY2(verifica.contains(QStringLiteral("<beginRtDocRefund docRefZ=\"0041\" docRefNumber=\"0007\" "
                                                  "docDate=\"091026\" checkOnly=\"1\">")),
                 qPrintable(verifica));
        QVERIFY(!verifica.contains(QStringLiteral("printRecItem")));
        QVERIFY(!verifica.contains(QStringLiteral("endFiscalReceipt")));

        const QString reso = QString::fromUtf8(xmlReso(c, proprio, QStringLiteral("STMTE000123"), conf, false));
        QVERIFY(!reso.contains(QStringLiteral("checkOnly")));
        QVERIFY(!reso.contains(QStringLiteral("fiscalSerial")));
        QVERIFY(reso.contains(QStringLiteral("unitPrice=\"350\"")));
        QVERIFY(reso.contains(QStringLiteral("payment=\"350\" paymentType=\"1\"")));
        QVERIFY(reso.contains(QStringLiteral("<endFiscalReceiptCut></endFiscalReceiptCut>")));
        // Rimborso sulla carta: il documento lo dice
        auto conCarta = c;
        conCarta.aggiungiPagamento({TipoPagamento::Carta, conCarta.totale()});
        QVERIFY(QString::fromUtf8(xmlReso(conCarta, proprio, QStringLiteral("STMTE000123"), conf, false))
                    .contains(QStringLiteral("payment=\"350\" paymentType=\"3\"")));

        // Documento di un altro registratore: matricola indicata.
        auto altro = proprio;
        altro.matricolaRt = QStringLiteral("STMTE999999");
        const QString annullo = QString::fromUtf8(xmlAnnullo(altro, QStringLiteral("STMTE000123"), false));
        QVERIFY2(annullo.contains(QStringLiteral("<beginRtDocAnnulment docRefZ=\"0041\" docRefNumber=\"0007\" "
                                                 "docDate=\"091026\" fiscalSerial=\"STMTE999999\">")),
                 qPrintable(annullo));
        QVERIFY(annullo.contains(QStringLiteral("<endFiscalReceiptCut></endFiscalReceiptCut>")));
    }

    void ristampa()
    {
        const QString xml = QString::fromUtf8(xmlRistampa());
        QVERIFY2(xml.contains("<printerFiscalReceipt>") && xml.contains("<printDuplicateReceipt></printDuplicateReceipt>"),
                 qPrintable(xml));
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) { return ok(risposta({})); });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita(), QStringLiteral("STMTE000123"));
        QVERIFY(rt.ristampaUltimoDocumento().ok);
        QCOMPARE(richieste.size(), 1);
        QVERIFY(richieste[0].contains("printDuplicateReceipt"));
    }

    void pagamento_senza_index()
    {
        Carrello c;
        c.aggiungiRiga({QUuid::createUuid(), QStringLiteral("Pane"), QStringLiteral("1"), {2200, {}}, Quantita::pezzi(1),
                        Money::fromCents(350), {}});
        c.aggiungiPagamento({TipoPagamento::Carta, Money::fromCents(350)});
        const QString senza = QString::fromUtf8(xmlScontrino(c, ConfigurazioneCustom::predefinita()));
        QVERIFY2(senza.contains(QStringLiteral(
                     "<printRecTotal description=\"CARTA\" payment=\"350\" paymentType=\"3\"></printRecTotal>")),
                 qPrintable(senza));
        // Impostazioni salvate con l'index: si manda solo paymentType (index non esiste nel protocollo)
        const QString vecchia = QString::fromUtf8(xmlScontrino(c, ConfigurazioneCustom::daTesto(QStringLiteral("carta=8/1"), {})));
        QVERIFY2(vecchia.contains(QStringLiteral(
                     "<printRecTotal description=\"CARTA\" payment=\"350\" paymentType=\"8\"></printRecTotal>")),
                 qPrintable(vecchia));
        QVERIFY(!vecchia.contains(QStringLiteral("index")));
    }

    void esenzioni_iva()
    {
        // responseBuf di getVatRate: VATIDX(2) VALUE(4) EXCODE(1) PROGFLAG(1) DESC(25)
        const auto senza = rigaIvaDaBuffer(QStringLiteral("04000001                         "));
        QVERIFY(senza.has_value());
        QCOMPARE(senza->codice, 4);
        QCOMPARE(senza->aliquota, 0);
        QVERIFY(!senza->haEsenzione());
        QVERIFY(senza->programmabile);
        const auto con = rigaIvaDaBuffer(QStringLiteral("04000041ESENTE ART.10"));
        QVERIFY(con.has_value() && con->haEsenzione());
        QCOMPARE(con->esenzione, QStringLiteral("4"));
        QCOMPARE(con->descrizione, QStringLiteral("ESENTE ART.10"));
        QCOMPARE(descriviEsenzione(*con), QStringLiteral("Aliquota 4 (0%): esenzione 4 — ESENTE ART.10"));
        QVERIFY(!rigaIvaDaBuffer(QStringLiteral("04")).has_value());
        QVERIFY(!rigaIvaDaBuffer(QStringLiteral("xx000001")).has_value());

        const auto r22 = rigaIvaDaBuffer(QStringLiteral("01220001"));
        QCOMPARE(controllaEsenzioni({*r22, *con}).size(), 0);
        const auto avvisi = controllaEsenzioni({*r22, *senza});
        QCOMPARE(avvisi.size(), 1);
        QVERIFY(avvisi.first().startsWith(QStringLiteral("Aliquota 4 (0%) senza natura")));

        // Codici a 0% da leggere: i primi 5 e quelli impostati in cassa
        const QMap<int, int> prog{{1, 2200}, {4, 0}, {5, 500}, {6, 0}, {9, 0}};
        QCOMPARE(codiciAZero(prog, ConfigurazioneCustom::daTesto({}, QStringLiteral("N4=9"))), (QList<int>{4, 9}));
    }

    void controllo_aliquote()
    {
        // Risposta vera della K3-F prima della correzione (16/12/2026): il 5% non c'è
        const auto prima = leggiRispostaCustom(
            "<response success=\"true\" status=\"0\"><addInfo><getVatTotalsOnDemand vatgroup=\"0\" doctype=\"0\">"
            "<vatTotals><vat1><rate>22.00</rate><gross>0.00</gross></vat1><vat2><rate>10.00</rate></vat2>"
            "<vat3><rate>4.00</rate></vat3><vat4><rate>0.00</rate></vat4><vat5><rate>0.00</rate></vat5>"
            "<vat6><rate>0.00</rate></vat6></vatTotals></getVatTotalsOnDemand></addInfo></response>");
        const auto programmate = aliquoteDaRisposta(prima);
        QCOMPARE(programmate.size(), 6);
        QCOMPARE(programmate.value(1), 2200);
        QCOMPARE(programmate.value(5), 0);
        QCOMPARE(descriviAliquote(programmate), QStringLiteral("1 = 22%, 2 = 10%, 3 = 4%, 4 = 0%, 5 = 0%"));

        const QList<QPair<int, AliquotaIva>> reparti{{1, {2200, {}}}, {2, {1000, {}}}, {3, {400, {}}},
                                                     {4, {0, QStringLiteral("N4")}}, {5, {500, {}}}};
        const auto avvisi = controllaAliquote(programmate, reparti, ConfigurazioneCustom::predefinita());
        QCOMPARE(avvisi.size(), 1);
        QVERIFY2(avvisi[0].contains(QStringLiteral("Reparto 5")) && avvisi[0].contains(QStringLiteral("5%")),
                 qPrintable(avvisi[0]));

        // Dopo la correzione (aliquota 5 = 5%): nessun avviso
        auto dopo = programmate;
        dopo[5] = 500;
        QVERIFY(controllaAliquote(dopo, reparti, ConfigurazioneCustom::predefinita()).isEmpty());

        // Codice impostato in cassa che sul registratore vale un'altra aliquota
        const auto conf = ConfigurazioneCustom::daTesto({}, QStringLiteral("1000=1"));
        const auto sbagliato = controllaAliquote(dopo, reparti, conf);
        QCOMPARE(sbagliato.size(), 1);
        QVERIFY2(sbagliato[0].contains(QStringLiteral("Reparto 2")) && sbagliato[0].contains(QStringLiteral("22%")),
                 qPrintable(sbagliato[0]));

        // Registratore che non ha risposto: niente avvisi inventati
        QVERIFY(controllaAliquote({}, reparti, conf).isEmpty());
    }

    void non_fiscale()
    {
        const QString xml = QString::fromUtf8(xmlNonFiscale({QStringLiteral("PROVA"), QStringLiteral("Caffè & latte")}));
        // printerNotFiscal: alla K3-F vera "printerNonFiscal" risulta un comando sconosciuto (9/12/2026)
        QVERIFY2(xml.contains("<printerNotFiscal>") && xml.contains("<beginNotFiscal></beginNotFiscal>")
                     && xml.contains("<endNotFiscal></endNotFiscal>"),
                 qPrintable(xml));
        QVERIFY2(xml.contains("<printNormal font=\"1\" data=\"PROVA\">"), qPrintable(xml));
        QVERIFY2(xml.contains("data=\"Caffe &amp; latte\""), qPrintable(xml));   // senza accenti

        // Riuscita: una sola richiesta.
        QList<QByteArray> richieste;
        StampanteCustomXml rt(std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) { return ok(risposta({})); }),
                              ConfigurazioneCustom::predefinita(), QStringLiteral("STMTE000123"));
        QVERIFY(rt.stampaNonFiscale({QStringLiteral("PROVA")}).ok);
        QCOMPARE(richieste.size(), 1);

        // Rifiutata: il documento rimasto aperto si chiude con resetPrinter, e l'errore è leggibile.
        QList<QByteArray> rifiutate;
        StampanteCustomXml rt2(std::make_unique<TrasportoFinto>(rifiutate, [](const QByteArray& x) {
                                   return ok(x.contains("printerNotFiscal") ? risposta({}, false, 16) : risposta({}));
                               }),
                               ConfigurazioneCustom::predefinita(), QStringLiteral("STMTE000123"));
        const auto e = rt2.stampaNonFiscale({QStringLiteral("PROVA")});
        QVERIFY(!e.ok);
        QVERIFY2(e.errore.contains(QStringLiteral("Carta")), qPrintable(e.errore));
        QCOMPARE(rifiutate.size(), 2);
        QVERIFY(rifiutate[1].contains("resetPrinter"));
    }

    void lettura_risposta()
    {
        const auto r = leggiRispostaCustom(risposta(QStringLiteral(
            "<elementList>lastCommand,printerStatus</elementList><lastCommand>endFiscalReceipt</lastCommand>"
            "<printerStatus>00000</printerStatus><nClose>0042</nClose><fiscalDoc>0008</fiscalDoc>")));
        QVERIFY(r.valida);
        QVERIFY(r.successo);
        QCOMPARE(r.radice, QStringLiteral("response"));
        QCOMPARE(r.valore(QStringLiteral("fiscalDoc")).toInt(), 8);
        QCOMPARE(r.valore(QStringLiteral("addInfo/nClose")), QStringLiteral("0042"));
        QVERIFY(!r.contiene(QStringLiteral("Doc")));   // solo nomi interi

        const auto errore = leggiRispostaCustom(risposta({}, false, 16));
        QVERIFY(errore.valida);
        QVERIFY(!errore.successo);
        QCOMPARE(errore.stato, 16);
        QVERIFY(messaggioErroreCustom(16).contains(QStringLiteral("Carta")));
        QVERIFY(!leggiRispostaCustom("<html>404").valida);
    }

    void totali_giornalieri()
    {
        const auto r = leggiRispostaCustom(risposta(QStringLiteral(
            "<dailyTotals><receiptsNum>0012</receiptsNum><receiptsTot>000012000</receiptsTot>"
            "<telematicCancelRecNum>0001</telematicCancelRecNum><telematicCancelRecTot>000001000</telematicCancelRecTot>"
            "<telematicRefundRecNum>0001</telematicRefundRecNum><telematicRefundRecTot>000000500</telematicRefundRecTot>"
            "<vatSalesTickets><vat1><rate>2200</rate><gross>000010000</gross><taxable>000008197</taxable>"
            "<tax>000001803</tax></vat1><vat2><rate>1000</rate><gross>000002000</gross><taxable>0</taxable>"
            "<tax>0</tax></vat2><vat3><rate>0400</rate><gross>000000000</gross></vat3></vatSalesTickets>"
            "<vatRefundTickets><vat1><rate>2200</rate><gross>000000500</gross></vat1></vatRefundTickets>"
            "<vatCanceledTickets><vat1><rate>2200</rate><gross>000001000</gross></vat1></vatCanceledTickets>"
            "</dailyTotals>")));
        const auto t = totaliDaGiornalieri(r);
        QVERIFY(t.presenti);
        QCOMPARE(t.documenti, 12);
        QCOMPARE(t.vendite, Money::fromCents(12000));
        QCOMPARE(t.annulli, Money::fromCents(1000));
        QCOMPARE(t.resi, Money::fromCents(500));
        QCOMPARE(t.totale, Money::fromCents(10500));
        QCOMPARE(t.perAliquota.value(2200), Money::fromCents(8500));
        QCOMPARE(t.perAliquota.value(1000), Money::fromCents(2000));
        QVERIFY(!t.perAliquota.contains(400));
        QVERIFY(!totaliDaGiornalieri(leggiRispostaCustom(risposta({}))).presenti);
    }

    void vendita()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(7, QStringLiteral("12.00")));
            return ok(risposta(QStringLiteral("<lastCommand>endFiscalReceipt</lastCommand>"
                                              "<dateTime>2026-10-13T10:15:00</dateTime>"
                                              "<nClose>0042</nClose><fiscalDoc>0008</fiscalDoc>")));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroDocumento, 8);
        QCOMPARE(e.numeroAzzeramento, 42);
        QCOMPARE(e.dataOra, QDateTime(QDate(2026, 10, 13), QTime(10, 15)));
        QCOMPARE(rt.matricola(), QStringLiteral("STMTE000123"));
        QCOMPARE(richieste.size(), 3);   // informazioni, ultimo documento, scontrino
        QVERIFY(richieste.last().contains("beginFiscalReceipt"));
    }

    void risposta_persa_scontrino_uscito()
    {
        QList<QByteArray> richieste;
        int letture = 0;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&letture](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("getVatTotalsOnDemand"))
                return ++letture == 1 ? ok(ultimo(7, QStringLiteral("12.00"))) : ok(ultimo(8, QStringLiteral("7.70")));
            RispostaTrasporto persa;
            persa.forseEseguita = true;
            persa.errore = QStringLiteral("nessuna risposta");
            return persa;
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroDocumento, 8);
        QCOMPARE(e.numeroAzzeramento, 42);
        for (const auto& r : richieste)
            QVERIFY(!r.contains("resetPrinter"));
    }

    void risposta_persa_scontrino_non_uscito()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(7, QStringLiteral("12.00")));
            if (xml.contains("resetPrinter"))
                return ok(risposta({}));
            RispostaTrasporto persa;
            persa.forseEseguita = true;
            persa.errore = QStringLiteral("nessuna risposta");
            return persa;
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY(!e.ok);
        QVERIFY2(e.errore.contains(QStringLiteral("non è stato emesso")), qPrintable(e.errore));
        QVERIFY(std::any_of(richieste.cbegin(), richieste.cend(), [](const QByteArray& r) { return r.contains("resetPrinter"); }));
    }

    // Risposta persa e registratore che per un momento non risponde nemmeno alla lettura
    // dell'ultimo documento (sta ancora stampando): si riprova, e lo scontrino uscito si ritrova.
    void risposta_persa_registratore_occupato()
    {
        QList<QByteArray> richieste;
        int letture = 0;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&letture](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            RispostaTrasporto persa;
            persa.forseEseguita = true;
            persa.errore = QStringLiteral("nessuna risposta");
            if (xml.contains("getVatTotalsOnDemand")) {
                ++letture;
                if (letture == 1)
                    return ok(ultimo(7, QStringLiteral("12.00")));
                return letture == 2 ? persa : ok(ultimo(8, QStringLiteral("7.70")));
            }
            return persa;
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        rt.impostaPausaRiprova(0);
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroDocumento, 8);
        QCOMPARE(letture, 3);
    }

    // Registratore sparito del tutto dopo l'invio: dopo i tentativi resta l'esito incerto, e non
    // si dice né "emesso" né "non emesso".
    void risposta_persa_registratore_sparito()
    {
        QList<QByteArray> richieste;
        int letture = 0;
        bool tornato = false;      // il registratore risponde di nuovo
        int ultimoNumero = 8;      // e questo è il suo ultimo documento, da 7,70
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (tornato && xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(ultimoNumero, QStringLiteral("7.70")));
            if (tornato)
                return ok(risposta(QStringLiteral("<nClose>0042</nClose><fiscalDoc>0009</fiscalDoc>")));
            if (xml.contains("getVatTotalsOnDemand") && ++letture == 1)
                return ok(ultimo(7, QStringLiteral("12.00")));
            RispostaTrasporto persa;
            persa.forseEseguita = true;
            persa.errore = QStringLiteral("nessuna risposta");
            return persa;
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        rt.impostaPausaRiprova(0);
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY(!e.ok);
        QVERIFY2(e.errore.contains(QStringLiteral("Esito incerto")), qPrintable(e.errore));
        QVERIFY2(!e.errore.contains(QStringLiteral("non è stato emesso")), qPrintable(e.errore));
        QCOMPARE(letture, 4);   // una prima dello scontrino, tre dopo
        for (const auto& r : richieste)
            QVERIFY(!r.contains("resetPrinter"));

        // Il registratore torna e il cassiere ripete il pagamento: l'ultimo documento è nuovo e
        // ha quel totale, quindi lo scontrino era uscito. Si registra quello, senza ristamparlo.
        tornato = true;
        const int inviate = richieste.size();
        const auto ritrovato = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(ritrovato.ok, qPrintable(ritrovato.errore));
        QCOMPARE(ritrovato.numeroDocumento, 8);
        QCOMPARE(richieste.size(), inviate + 1);   // solo la lettura dell'ultimo documento
        QVERIFY(!richieste.last().contains("beginFiscalReceipt"));

        // La vendita dopo è una vendita normale: si stampa.
        const auto dopo = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(dopo.ok, qPrintable(dopo.errore));
        QCOMPARE(dopo.numeroDocumento, 9);
        QVERIFY(richieste.last().contains("beginFiscalReceipt"));
    }

    // Esito incerto, ma lo scontrino NON era uscito (ultimo documento invariato): ripetendo il
    // pagamento si stampa normalmente.
    void esito_incerto_scontrino_non_uscito_si_ristampa()
    {
        QList<QByteArray> richieste;
        int letture = 0;
        bool tornato = false;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (tornato && xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(7, QStringLiteral("12.00")));
            if (tornato)
                return ok(risposta(QStringLiteral("<nClose>0042</nClose><fiscalDoc>0008</fiscalDoc>")));
            if (xml.contains("getVatTotalsOnDemand") && ++letture == 1)
                return ok(ultimo(7, QStringLiteral("12.00")));
            RispostaTrasporto persa;
            persa.forseEseguita = true;
            persa.errore = QStringLiteral("nessuna risposta");
            return persa;
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        rt.impostaPausaRiprova(0);
        QVERIFY(!rt.emettiDocumentoCommerciale(carrelloDiProva()).ok);
        tornato = true;
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroDocumento, 8);
        QVERIFY(richieste.last().contains("beginFiscalReceipt"));
    }

    void codice_a_barre_in_fondo()
    {
        auto conf = ConfigurazioneCustom::predefinita();
        auto c = carrelloDiProva();
        c.impostaCodiceBarre(QStringLiteral("9912345678909"));
        QVERIFY(!xmlScontrino(c, conf).contains("printBarCode"));   // spento finché non si prova
        for (int modo = 1; modo <= kModiBarcode; ++modo) {
            conf.barcode = modo;
            const auto xml = xmlScontrino(c, conf);
            const int dove = xml.indexOf("<printBarCode ");
            QVERIFY(dove > xml.lastIndexOf("printRecTotal"));
            QVERIFY(dove < xml.indexOf("endFiscalReceiptCut"));
            QVERIFY(xml.contains("code=\"9912345678909\""));
            const auto prova = xmlProvaBarcode(modo, QStringLiteral("9912345678909"));
            QVERIFY(prova.contains("printerNotFiscal") && prova.contains("printBarCode"));
            QVERIFY(!prova.contains("Fiscal>") || !prova.contains("beginFiscalReceipt"));
        }
        c.impostaCodiceBarre({});
        QVERIFY(!xmlScontrino(c, conf).contains("printBarCode"));
    }

    // Il registratore non vuole il codice a barre: la vendita esce lo stesso, senza, una volta sola
    void codice_a_barre_rifiutato()
    {
        for (const bool uscitoLoStesso : {false, true}) {
            QList<QByteArray> richieste;
            int numero = 7;
            QString totale = QStringLiteral("12.00");
            auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&](const QByteArray& xml) {
                if (xml.contains("getInfo"))
                    return ok(info(41));
                if (xml.contains("getVatTotalsOnDemand"))
                    return ok(ultimo(numero, totale));
                if (xml.contains("resetPrinter"))
                    return ok(risposta({}));
                if (xml.contains("printBarCode")) {
                    if (uscitoLoStesso) {
                        ++numero;
                        totale = QStringLiteral("7.70");
                    }
                    return ok(risposta({}, false, 3));
                }
                ++numero;
                totale = QStringLiteral("7.70");
                return ok(risposta(QStringLiteral("<nClose>0042</nClose><fiscalDoc>%1</fiscalDoc>").arg(numero, 4, 10, QChar('0'))));
            });
            auto conf = ConfigurazioneCustom::predefinita();
            conf.barcode = 1;
            StampanteCustomXml rt(std::move(trasporto), conf);
            rt.impostaPausaRiprova(0);
            auto c = carrelloDiProva();
            c.impostaCodiceBarre(QStringLiteral("9912345678909"));
            const auto e = rt.emettiDocumentoCommerciale(c);
            QVERIFY2(e.ok, qPrintable(e.errore));
            QCOMPARE(e.numeroDocumento, 8);
            QCOMPARE(numero, 8);   // un documento solo
            QVERIFY(e.avvisi.join(' ').contains(QStringLiteral("codice a barre")));
            QCOMPARE(rt.modoBarcode(), 0);
            const auto scontrini = std::count_if(richieste.cbegin(), richieste.cend(), [](const QByteArray& r) { return r.contains("beginFiscalReceipt"); });
            QCOMPARE(scontrini, uscitoLoStesso ? 1 : 2);
        }
    }

    // Carta finita col codice a barre acceso: non è colpa sua, resta acceso e non si riprova
    void codice_a_barre_e_carta_finita()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(7, QStringLiteral("12.00")));
            if (xml.contains("resetPrinter"))
                return ok(risposta({}));
            return ok(risposta({}, false, 16));
        });
        auto conf = ConfigurazioneCustom::predefinita();
        conf.barcode = 1;
        StampanteCustomXml rt(std::move(trasporto), conf);
        auto c = carrelloDiProva();
        c.impostaCodiceBarre(QStringLiteral("9912345678909"));
        QVERIFY(!rt.emettiDocumentoCommerciale(c).ok);
        QCOMPARE(rt.modoBarcode(), 1);
        QCOMPARE(std::count_if(richieste.cbegin(), richieste.cend(), [](const QByteArray& r) { return r.contains("beginFiscalReceipt"); }), 1);
    }

    void scontrino_rifiutato()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(7, QStringLiteral("12.00")));
            if (xml.contains("resetPrinter"))
                return ok(risposta({}));
            return ok(risposta({}, false, 16));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY(!e.ok);
        QVERIFY(e.errore.contains(QStringLiteral("Carta finita")));
        QVERIFY(richieste.last().contains("resetPrinter"));
    }

    void registratore_spento()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) {
            RispostaTrasporto r;
            r.errore = QStringLiteral("collegamento non riuscito");
            return r;
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita(), QStringLiteral("STMTE000123"));
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY(!e.ok);
        QVERIFY(e.errore.contains(QStringLiteral("non raggiungibile")));
        QCOMPARE(richieste.size(), 1);   // nessuno scontrino inviato
        QVERIFY(!rt.stato().ok);
    }

    void riga_senza_reparto()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) { return ok(info(1)); });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        Carrello c;
        c.aggiungiRiga({QUuid::createUuid(), QStringLiteral("Libero"), {}, {2200, {}}, Quantita::pezzi(1),
                        Money::fromCents(100), {}});
        c.aggiungiPagamento({TipoPagamento::Contanti, Money::fromCents(100)});
        const auto e = rt.emettiDocumentoCommerciale(c);
        QVERIFY(!e.ok);
        QVERIFY(e.errore.contains(QStringLiteral("reparto")));
        QVERIFY(richieste.isEmpty());
    }

    void reso_verificato()
    {
        QList<QByteArray> richieste;
        QString esitoVerifica = QStringLiteral("0");
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&esitoVerifica](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(41));
            if (xml.contains("checkOnly"))
                return ok(risposta(QStringLiteral("<responseBuf>%1</responseBuf>").arg(esitoVerifica)));
            return ok(risposta(QStringLiteral("<nClose>0042</nClose><fiscalDoc>0009</fiscalDoc>")));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        Carrello c;
        c.aggiungiRiga({QUuid::createUuid(), QStringLiteral("Pane"), QStringLiteral("1"), {2200, {}},
                        Quantita::pezzi(1), Money::fromCents(350), {}});
        const RiferimentoDocumento rif{QStringLiteral("STMTE000123"), QDate(2026, 10, 13), 42, 8};

        auto e = rt.reso(c, rif);
        QVERIFY(!e.ok);
        QVERIFY(e.errore.contains(QStringLiteral("non trovato")));

        esitoVerifica = QStringLiteral("1");
        e = rt.reso(c, rif);
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroDocumento, 9);
        QVERIFY(richieste.last().contains("beginRtDocRefund"));
        QVERIFY(!richieste.last().contains("checkOnly"));

        // Venduto col simulatore: niente numero del registratore, niente reso fiscale.
        QVERIFY(!rt.annullo({QStringLiteral("STMTE000123"), QDate(2026, 10, 13), 0, 0}).ok);
    }

    void chiusura()
    {
        QList<QByteArray> richieste;
        int infoLette = 0;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&infoLette](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(++infoLette == 1 ? 41 : 42));
            if (xml.contains("getDailyTotals"))
                return ok(risposta(QStringLiteral(
                    "<dailyTotals><receiptsNum>2</receiptsNum><receiptsTot>000001500</receiptsTot>"
                    "<vatSalesTickets><vat1><rate>2200</rate><gross>000001500</gross></vat1></vatSalesTickets>"
                    "</dailyTotals>")));
            return ok(risposta(QStringLiteral("<lastCommand>printZReport</lastCommand>")));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        QVERIFY(rt.leggiInformazioni());
        const auto e = rt.chiusuraGiornaliera();
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroAzzeramento, 42);
        QVERIFY(e.totali.presenti);
        QCOMPARE(e.totali.totale, Money::fromCents(1500));
        QCOMPARE(e.totali.documenti, 2);
        QCOMPARE(e.totali.perAliquota.value(2200), Money::fromCents(1500));
        QVERIFY(richieste[1].contains("getDailyTotals"));
        QVERIFY(richieste[2].contains("<printerFiscalReport>"));
        QVERIFY(richieste[2].contains("printZReport"));
    }

    // Annullo e chiusura con la risposta persa: si chiede al registratore se sono usciti
    void annullo_e_chiusura_con_risposta_persa()
    {
        for (const bool uscito : {true, false}) {
            QList<QByteArray> richieste;
            bool fatto = false;
            RispostaTrasporto persa;
            persa.forseEseguita = true;
            persa.errore = QStringLiteral("rete caduta");
            auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&](const QByteArray& xml) {
                if (xml.contains("getInfo"))
                    return ok(info(fatto && uscito ? 42 : 41));
                if (xml.contains("checkOnly"))
                    return ok(risposta(fatto && uscito ? QStringLiteral("<responseBuf>2</responseBuf>")
                                                       : QStringLiteral("<responseBuf>1</responseBuf>")));
                if (xml.contains("beginRtDocAnnulment") || xml.contains("printZReport")) {
                    fatto = true;
                    return persa;
                }
                return ok(risposta({}));
            });
            StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
            rt.impostaPausaRiprova(0);
            QVERIFY(rt.leggiInformazioni());
            const RiferimentoDocumento rif{rt.matricola(), QDate(2026, 10, 9), 42, 7};
            const auto a = rt.annullo(rif);
            QCOMPARE(a.ok, uscito);
            QCOMPARE(a.incerto, !uscito);
            fatto = false;
            const auto z = rt.chiusuraGiornaliera();
            QCOMPARE(z.ok, uscito);
            if (uscito)
                QCOMPARE(z.numeroAzzeramento, 42);
            int inviate = 0;   // mai due volte
            for (const auto& r : richieste)
                inviate += r.contains("printZReport") || (r.contains("beginRtDocAnnulment") && !r.contains("checkOnly"));
            QCOMPARE(inviate, 2);
        }
    }

    void registro_e_addestramento()
    {
        QTemporaryDir dir;
        // Un registro di 40 giorni fa si cancella, uno di ieri resta
        const auto vecchio = dir.filePath(QStringLiteral("rt-%1.log").arg(QDate::currentDate().addDays(-40).toString("yyyyMMdd")));
        const auto ieri = dir.filePath(QStringLiteral("rt-%1.log").arg(QDate::currentDate().addDays(-1).toString("yyyyMMdd")));
        for (const auto& f : {vecchio, ieri}) {
            QFile x(f);
            QVERIFY(x.open(QIODevice::WriteOnly));
        }
        QList<QByteArray> richieste;
        bool simulazione = true;
        auto trasporto = std::make_unique<TrasportoConRegistro>(
            std::make_unique<TrasportoFinto>(richieste, [&](const QByteArray&) {
                RispostaTrasporto r;
                r.ricevuta = true;
                r.corpo = QStringLiteral("<?xml version=\"1.0\"?><infoResp success=\"true\" status=\"0\">"
                                         "<serialNumber>STMTE000123</serialNumber><zSetNumber>3</zSetNumber>"
                                         "<simulation>%1</simulation></infoResp>")
                              .arg(simulazione ? "SI" : "NO")
                              .toUtf8();
                return r;
            }),
            dir.path());
        const QString oggi = trasporto->fileDiOggi();
        QVERIFY(!QFile::exists(vecchio));
        QVERIFY(QFile::exists(ieri));

        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        QVERIFY(rt.leggiInformazioni());
        QVERIFY(rt.inAddestramento());
        simulazione = false;
        QVERIFY(rt.leggiInformazioni());
        QVERIFY(!rt.inAddestramento());

        QFile f(oggi);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString testo = QString::fromUtf8(f.readAll());
        QCOMPARE(testo.count(QStringLiteral("---- richiesta")), 2);
        QVERIFY(testo.contains(QStringLiteral("getInfo")));
        QVERIFY(testo.contains(QStringLiteral("<simulation>NO</simulation>")));
    }

    // Controllo preventivo (dry-run): errori = scontrini che il registratore vero rifiuterebbe.
    void validazione_preventiva()
    {
        const auto conf = ConfigurazioneCustom::predefinita();
        const auto buono = validaScontrinoCustom(carrelloDiProva(), conf);
        QVERIFY2(buono.ok(), qPrintable(buono.errori.join('\n')));
        // "Caffè & latte": l'accento si perde sullo scontrino
        QVERIFY(buono.avvisi.join(' ').contains(QStringLiteral("Caffe & latte")));

        Carrello c;
        RigaCarrello lunga{QUuid::createUuid(), QStringLiteral("Detersivo lavatrice concentrato 3 litri"),
                           QStringLiteral("1"), {2200, {}}, Quantita::pezzi(1), Money::fromCents(500), {}};
        RigaCarrello reparto{QUuid::createUuid(), QStringLiteral("Pasta"), QStringLiteral("150"), {400, {}},
                             Quantita::pezzi(1), Money::fromCents(100), {}};
        RigaCarrello iva{QUuid::createUuid(), QStringLiteral("Strano"), QStringLiteral("1"), {700, {}},
                         Quantita::pezzi(1), Money::fromCents(100), {}};
        RigaCarrello esente{QUuid::createUuid(), QStringLiteral("Esente senza natura"), QStringLiteral("4"), {0, {}},
                            Quantita::pezzi(1), Money::fromCents(100), {}};
        for (const auto& r : {lunga, reparto, iva, esente})
            c.aggiungiRiga(r);
        c.aggiungiPagamento({TipoPagamento::Carta, Money::fromCents(10000)});   // resto su carta
        c.impostaCodiceFiscale(QStringLiteral("ABC"));
        const auto v = validaScontrinoCustom(c, conf);
        const QString errori = v.errori.join('\n');
        QVERIFY(!v.ok());
        QVERIFY2(errori.contains(QStringLiteral("reparto \"150\"")), qPrintable(errori));
        QVERIFY2(errori.contains(QStringLiteral("aliquota IVA 7%")), qPrintable(errori));
        QVERIFY2(errori.contains(QStringLiteral("\"Esente senza natura\": aliquota IVA 0%")), qPrintable(errori));
        QVERIFY2(errori.contains(QStringLiteral("resto si dà solo in contanti")), qPrintable(errori));
        QVERIFY2(errori.contains(QStringLiteral("\"ABC\" non valido")), qPrintable(errori));
        QVERIFY(v.avvisi.join(' ').contains(QStringLiteral("tagliata a 22 caratteri: \"Detersivo lavatrice co\"")));

        Carrello poco = carrelloDiProva();
        poco.aggiungiPagamento({TipoPagamento::Contanti, Money::fromCents(-5)});
        QVERIFY(!validaScontrinoCustom(poco, conf).ok());
    }

    void prova_stampa()
    {
        const QString xml = QString::fromUtf8(xmlProvaStampa(QDateTime(QDate(2026, 12, 11), QTime(10, 5))));
        QVERIFY2(xml.contains(QStringLiteral("<printerNotFiscal>")), qPrintable(xml));
        QVERIFY(xml.contains(QStringLiteral("PROVA STAMPA - NON FISCALE")));
        QVERIFY(xml.contains(QStringLiteral("11/12/2026 10:05")));
        QVERIFY(!xml.contains(QStringLiteral("printNotFiscalHeader")));

        // Stampa eseguita
        QList<QByteArray> richieste;
        StampanteCustomXml buona(std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) {
                                     return ok(risposta(QStringLiteral("<lastCommand>endNotFiscal</lastCommand>")));
                                 }),
                                 ConfigurazioneCustom::predefinita());
        const auto si = buona.provaStampa();
        QVERIFY2(si.ok, qPrintable(si.errore));
        QCOMPARE(richieste.size(), 1);

        // Il registratore risponde alle letture ma la stampa resta senza risposta (modo FPU RS232)
        richieste.clear();
        StampanteCustomXml bloccata(std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& x) {
                                        if (x.contains("printerNotFiscal")) {
                                            RispostaTrasporto r;
                                            r.forseEseguita = true;
                                            r.errore = QStringLiteral("nessuna risposta entro 30 secondi");
                                            return r;
                                        }
                                        return ok(risposta(QStringLiteral("<printerStatus>00000</printerStatus>")));
                                    }),
                                    ConfigurazioneCustom::predefinita());
        const auto no = bloccata.provaStampa();
        QVERIFY(!no.ok);
        QVERIFY2(no.errore.contains(QStringLiteral("FPU RS232")), qPrintable(no.errore));
        QCOMPARE(richieste.size(), 2);
        QVERIFY(richieste[1].contains("queryPrinterStatus"));

        // Registratore spento: niente diagnosi FPU
        richieste.clear();
        StampanteCustomXml spenta(std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) {
                                      RispostaTrasporto r;
                                      r.forseEseguita = true;
                                      r.errore = QStringLiteral("nessuna risposta");
                                      return r;
                                  }),
                                  ConfigurazioneCustom::predefinita());
        const auto spento = spenta.provaStampa();
        QVERIFY(!spento.ok);
        QVERIFY(!spento.errore.contains(QStringLiteral("FPU")));
        QVERIFY(spento.errore.contains(QStringLiteral("non raggiungibile")));
    }

    void simulazione_xml()
    {
        auto c = carrelloDiProva();
        c.impostaCodiceFiscale(QStringLiteral("RSSMRA80A01H501U"));
        const QDateTime quando(QDate(2026, 12, 1), QTime(18, 30));
        const QString xml = QString::fromUtf8(xmlScontrinoSimulato(c, ConfigurazioneCustom::predefinita(), quando));
        QVERIFY2(xml.contains(QStringLiteral("<printerNotFiscal>")), qPrintable(xml));
        QVERIFY(xml.contains(QStringLiteral("<beginNotFiscal></beginNotFiscal>")));
        QVERIFY(xml.contains(QStringLiteral("<printNotFiscalHeader></printNotFiscalHeader>")));
        QVERIFY(xml.indexOf(QStringLiteral("endNotFiscal")) > xml.lastIndexOf(QStringLiteral("printNormal")));
        QVERIFY(xml.trimmed().endsWith(QStringLiteral("</printerNotFiscal>")));
        // Niente comandi fiscali
        for (const auto* fiscale : {"printerFiscalReceipt", "printRecItem", "printRecTotal", "beginFiscalReceipt", "fixedLines"})
            QVERIFY2(!xml.contains(QLatin1String(fiscale)), fiscale);
        QCOMPARE(xml.count(QStringLiteral("*** SIMULAZIONE - NON FISCALE ***")), 2);

        const auto righe = righeSimulazione(c, ConfigurazioneCustom::predefinita(), quando);
        for (const auto& r : righe)
            QVERIFY2(r.size() <= kColonneCarta80, qPrintable(r));
        const QString testo = righe.join('\n');
        QVERIFY2(testo.contains(QStringLiteral("Pane                   R1 22%")), qPrintable(testo));
        QVERIFY(testo.contains(QStringLiteral("  3 x 1,20")));
        QVERIFY(testo.contains(QStringLiteral("Caffe & latte")));
        QVERIFY(testo.contains(QStringLiteral("  0,350 x 2,00")));
        QVERIFY(testo.contains(QStringLiteral("  SCONTO")));
        QVERIFY(testo.contains(QStringLiteral("-0,10")));
        QVERIFY(testo.contains(QStringLiteral("01/12/2026 18:30")));
        QVERIFY(testo.contains(QStringLiteral("C.F./P.IVA CLIENTE: RSSMRA80A01H501U")));
        QVERIFY(testo.contains(QStringLiteral("NON VALIDO AI FINI FISCALI")));
        // Importi allineati a destra a 42 colonne
        const auto totale = std::find_if(righe.cbegin(), righe.cend(), [](const QString& r) { return r.startsWith("TOTALE EURO"); });
        QVERIFY(totale != righe.cend());
        QCOMPARE(totale->size(), kColonneCarta80);
        QVERIFY(totale->endsWith(QStringLiteral("7,70")));
        QVERIFY(testo.contains(QRegularExpression(QStringLiteral("RESTO +2,30"))));
    }

    // In prova: solo il documento non fiscale; resi, annulli e chiusura Z non partono nemmeno.
    void modalita_prova()
    {
        QTemporaryDir dir;
        QList<QByteArray> richieste;
        auto registro = std::make_unique<TrasportoConRegistro>(
            std::make_unique<TrasportoFinto>(richieste, [](const QByteArray&) {
                return ok(risposta(QStringLiteral("<lastCommand>endNotFiscal</lastCommand>")));
            }),
            dir.path());
        const QString fileRegistro = registro->fileDiOggi();
        StampanteCustomXml rt(std::move(registro), ConfigurazioneCustom::predefinita());
        QVERIFY(!rt.modalitaProva());
        rt.impostaModalitaProva(true);
        QVERIFY(rt.modalitaProva());

        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(e.numeroDocumento, 0);
        QVERIFY(!e.avvisi.isEmpty());   // l'accento di "Caffè"
        QCOMPARE(richieste.size(), 1);  // niente getInfo né lettura dell'ultimo documento
        QVERIFY(richieste[0].contains("<printerNotFiscal>"));
        QVERIFY(!richieste[0].contains("printerFiscalReceipt"));

        const RiferimentoDocumento rif{QStringLiteral("STMTE000123"), QDate::currentDate(), 42, 8};
        Carrello reso;
        reso.aggiungiRiga(carrelloDiProva().righe().first());
        for (const auto& rifiutato : {rt.reso(reso, rif), rt.annullo(rif), rt.chiusuraGiornaliera()}) {
            QVERIFY(!rifiutato.ok);
            QVERIFY2(rifiutato.errore.contains(QStringLiteral("Modalità prova")), qPrintable(rifiutato.errore));
        }
        QCOMPARE(richieste.size(), 1);   // nessun documento fiscale mandato

        // Scontrino che il registratore rifiuterebbe: non si stampa nemmeno la simulazione
        Carrello sbagliato = carrelloDiProva();
        sbagliato.impostaCodiceFiscale(QStringLiteral("XYZ"));
        const auto no = rt.emettiDocumentoCommerciale(sbagliato);
        QVERIFY(!no.ok);
        QVERIFY2(no.errore.contains(QStringLiteral("sarebbe rifiutato")), qPrintable(no.errore));
        QCOMPARE(richieste.size(), 1);

        // Registro: controllo, scontrino fiscale equivalente (non inviato), richiesta e risposta
        QFile f(fileRegistro);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString testo = QString::fromUtf8(f.readAll());
        QVERIFY(testo.contains(QStringLiteral("SIMULAZIONE NON FISCALE - controllo preventivo: 0 errori")));
        QVERIFY(testo.contains(QStringLiteral("scontrino fiscale equivalente (NON inviato)")));
        QVERIFY(testo.contains(QStringLiteral("---- richiesta")));
        QVERIFY(testo.contains(QStringLiteral("<printerNotFiscal>")));
        QVERIFY(testo.contains(QStringLiteral("<lastCommand>endNotFiscal</lastCommand>")));
        QVERIFY(testo.contains(QStringLiteral("SIMULAZIONE stampata")));
        QVERIFY(testo.contains(QStringLiteral("ERRORE: Codice fiscale")));
        QVERIFY(testo.contains(QStringLiteral("la chiusura Z rifiutato")));
    }

    void modalita_prova_rifiutata_dal_registratore()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("resetPrinter"))
                return ok(risposta({}));
            return ok(risposta({}, false, 9));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        rt.impostaModalitaProva(true);
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY(!e.ok);
        QVERIFY2(e.errore.startsWith(QStringLiteral("SIMULAZIONE non stampata")), qPrintable(e.errore));
        QCOMPARE(richieste.size(), 2);   // documento non fiscale rifiutato, poi chiuso con resetPrinter
        QVERIFY(richieste.last().contains("resetPrinter"));
    }

    // Utente e password del servizio XML: intestazione Basic a ogni POST; 401 dà un messaggio chiaro.
    void autenticazione_http()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray ricevuta;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto* s = server.nextPendingConnection();
            QObject::connect(s, &QTcpSocket::readyRead, s, [&, s] {
                ricevuta += s->readAll();
                const int fine = ricevuta.indexOf("\r\n\r\n");
                if (fine < 0)
                    return;
                const auto m = QRegularExpression(QStringLiteral("Content-Length: *(\\d+)"),
                                                  QRegularExpression::CaseInsensitiveOption)
                                   .match(QString::fromLatin1(ricevuta.left(fine)));
                if (ricevuta.size() < fine + 4 + m.captured(1).toInt())
                    return;
                // Qt scrive i nomi delle intestazioni in minuscolo
                const bool ok = ricevuta.toLower().contains(
                    "authorization: basic " + QByteArray("STMTE000123:STMTE000123").toBase64().toLower());
                const QByteArray corpo = ok ? risposta({}) : QByteArray();
                s->write((ok ? QByteArray("HTTP/1.1 200 OK\r\n") : QByteArray("HTTP/1.1 401 Unauthorized\r\n"))
                         + "Content-Type: text/xml\r\nConnection: close\r\nContent-Length: "
                         + QByteArray::number(corpo.size()) + "\r\n\r\n" + corpo);
                s->disconnectFromHost();
            });
        });
        const QString indirizzo = QStringLiteral("127.0.0.1:%1").arg(server.serverPort());

        TrasportoHttpCustom senza(indirizzo);
        ricevuta.clear();
        auto r = senza.invia("<printerCommand><queryPrinterStatus/></printerCommand>", 5000);
        QVERIFY(!r.ricevuta);
        QVERIFY(!r.forseEseguita);
        QVERIFY2(r.errore.contains(QStringLiteral("utente e password")), qPrintable(r.errore));

        TrasportoHttpCustom sbagliata(indirizzo, QStringLiteral("STMTE000123"), QStringLiteral("altra"));
        ricevuta.clear();
        r = sbagliata.invia("<printerCommand><queryPrinterStatus/></printerCommand>", 5000);
        QVERIFY(!r.ricevuta);
        QVERIFY2(r.errore.contains(QStringLiteral("non accettati")), qPrintable(r.errore));

        TrasportoHttpCustom giusta(indirizzo, QStringLiteral("STMTE000123"), QStringLiteral("STMTE000123"));
        ricevuta.clear();
        r = giusta.invia("<printerCommand><queryPrinterStatus/></printerCommand>", 5000);
        QVERIFY2(r.ricevuta, qPrintable(r.errore));
        QVERIFY(r.corpo.contains("success=\"true\""));

        // Password corretta nelle Impostazioni: vale subito, senza riavviare
        sbagliata.impostaAccesso(QStringLiteral("STMTE000123"), QStringLiteral("STMTE000123"));
        ricevuta.clear();
        QVERIFY(sbagliata.invia("<printerCommand><queryPrinterStatus/></printerCommand>", 5000).ricevuta);
    }

    // Registro della K3-F del 24/12/2026: dopo la fine lo scontrino resta aperto (receiptStep 5, senza
    // fiscalDoc), l'ultimo documento è ancora quello di prima e un'altra apertura è rifiutata con 5
    // finché resetPrinter non lo chiude.
    void documento_rimasto_aperto()
    {
        QList<QByteArray> richieste;
        int numero = 29, emessi = 0;
        bool aperto = true;   // lasciato aperto da qualcun altro
        bool perdi = false;
        const auto fine = [](const char* comando, int passo) {
            return QStringLiteral("<lastCommand>%1</lastCommand><dateTime>2026-12-24T18:13:17</dateTime>"
                                  "<fpStatus>%2</fpStatus><receiptStep>%3</receiptStep>")
                .arg(QLatin1String(comando), passo ? QStringLiteral("100") : QStringLiteral("000")).arg(passo);
        };
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [&](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(109));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(numero, numero == 29 ? QStringLiteral("16.90") : QStringLiteral("7.70")));
            if (xml.contains("resetPrinter")) {
                if (aperto)
                    ++numero;
                aperto = false;
                return ok(risposta(QStringLiteral("<responseBuf>ERR05</responseBuf>") + fine("resetPrinter", 0)));
            }
            const bool annullo = xml.contains("beginRtDocAnnulment");
            if (aperto)
                return ok(risposta(fine(annullo ? "beginRtDocAnnulment" : "beginFiscalReceipt", 5), false, 5));
            if (annullo)
                return ok(risposta(QStringLiteral("<responseBuf>0</responseBuf>")));
            aperto = true;
            ++emessi;
            if (perdi) {
                RispostaTrasporto persa;
                persa.forseEseguita = true;
                persa.errore = QStringLiteral("nessuna risposta");
                return persa;
            }
            return ok(risposta(fine("endFiscalReceipt", 5)));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        rt.impostaPausaRiprova(0);

        auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(emessi, 1);
        QCOMPARE(e.numeroDocumento, 31);   // il 30 è quello rimasto aperto prima
        QVERIFY(e.avvisi.isEmpty());

        e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(emessi, 2);
        QCOMPARE(e.numeroDocumento, 32);

        // Risposta persa con lo scontrino in sospeso: chiuderlo lo fa uscire, non si dice "non emesso"
        perdi = true;
        e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(e.ok, qPrintable(e.errore));
        QCOMPARE(emessi, 3);
        QCOMPARE(e.numeroDocumento, 33);

        // Anche il controllo dell'annullo chiude prima quello rimasto aperto
        aperto = true;
        e = rt.annullo({QStringLiteral("STMTE000123"), QDate(2026, 12, 24), 110, 32});
        QVERIFY(!e.ok);
        QVERIFY2(e.errore.contains(QStringLiteral("non trovato")), qPrintable(e.errore));
        QVERIFY(!aperto);
    }

    // Il registratore non dà il numero e l'ultimo documento è quello di prima: non si salva il numero sbagliato
    void numero_non_ricevuto()
    {
        QList<QByteArray> richieste;
        auto trasporto = std::make_unique<TrasportoFinto>(richieste, [](const QByteArray& xml) {
            if (xml.contains("getInfo"))
                return ok(info(109));
            if (xml.contains("getVatTotalsOnDemand"))
                return ok(ultimo(30, QStringLiteral("7.70")));
            return ok(risposta(QStringLiteral("<receiptStep>0</receiptStep>")));
        });
        StampanteCustomXml rt(std::move(trasporto), ConfigurazioneCustom::predefinita());
        const auto e = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY(e.ok);
        QCOMPARE(e.numeroDocumento, 0);
        QCOMPARE(e.avvisi.size(), 1);
    }

    // Con il registratore finto acceso (strumenti/rt-finto/rt_finto.py) e MDR_RT_FINTO=127.0.0.1:8099:
    // vendita, reso, annullo e chiusura passando dall'HTTP vero.
    void rete_finta()
    {
        const QString indirizzo = qEnvironmentVariable("MDR_RT_FINTO");
        if (indirizzo.isEmpty())
            QSKIP("MDR_RT_FINTO non impostata");
        auto conf = ConfigurazioneCustom::daTesto({}, QStringLiteral("2200=1; 1000=2; 400=3"));
        StampanteCustomXml rt(std::make_unique<TrasportoHttpCustom>(indirizzo), conf);
        QString errore;
        QVERIFY2(rt.leggiInformazioni(&errore), qPrintable(errore));
        QVERIFY(rt.stato().ok);

        // Modalità prova: documento non fiscale su HTTP, nessun documento fiscale in più
        {
            StampanteCustomXml prova(std::make_unique<TrasportoHttpCustom>(indirizzo), conf);
            prova.impostaModalitaProva(true);
            const auto simulata = prova.emettiDocumentoCommerciale(carrelloDiProva());
            QVERIFY2(simulata.ok, qPrintable(simulata.errore));
            QCOMPARE(simulata.numeroDocumento, 0);
        }

        const auto vendita = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(vendita.ok, qPrintable(vendita.errore));
        const auto seconda = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(seconda.ok, qPrintable(seconda.errore));
        QCOMPARE(seconda.numeroDocumento, vendita.numeroDocumento + 1);

        Carrello reso;
        reso.aggiungiRiga(carrelloDiProva().righe().first());
        const RiferimentoDocumento rif{rt.matricola(), QDate::currentDate(), vendita.numeroAzzeramento,
                                       vendita.numeroDocumento};
        const auto r = rt.reso(reso, rif);
        QVERIFY2(r.ok, qPrintable(r.errore));
        const RiferimentoDocumento rif2{rt.matricola(), QDate::currentDate(), seconda.numeroAzzeramento,
                                        seconda.numeroDocumento};
        const auto a = rt.annullo(rif2);
        QVERIFY2(a.ok, qPrintable(a.errore));
        QVERIFY(!rt.annullo(rif2).ok);   // già annullato
        QVERIFY(rt.aperturaCassetto().ok);
        QVERIFY(rt.ristampaUltimoDocumento().ok);

        const auto z = rt.chiusuraGiornaliera();
        QVERIFY2(z.ok, qPrintable(z.errore));
        QCOMPARE(z.numeroAzzeramento, vendita.numeroAzzeramento);
        QVERIFY(z.totali.presenti);
        QCOMPARE(z.totali.vendite, Money::fromCents(2 * 770));
        QCOMPARE(z.totali.resi, Money::fromCents(350));
        QCOMPARE(z.totali.annulli, Money::fromCents(770));
        QCOMPARE(z.totali.totale, Money::fromCents(420));
        QCOMPARE(z.totali.perAliquota.value(2200), Money::fromCents(0));
        QCOMPARE(z.totali.perAliquota.value(1000), Money::fromCents(360));
        QCOMPARE(z.totali.perAliquota.value(400), Money::fromCents(60));

        // Dopo la Z la numerazione riparte nell'azzeramento successivo.
        const auto dopo = rt.emettiDocumentoCommerciale(carrelloDiProva());
        QVERIFY2(dopo.ok, qPrintable(dopo.errore));
        QCOMPARE(dopo.numeroAzzeramento, z.numeroAzzeramento + 1);
        QCOMPARE(dopo.numeroDocumento, 1);
    }
};

QTEST_GUILESS_MAIN(TestCustom)
#include "test_custom.moc"
