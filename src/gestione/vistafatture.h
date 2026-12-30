#pragma once

#include "vistaserver.h"

#include <QJsonObject>

class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;

namespace mdr {

class TabellaServer;

// Fatture elettroniche: elenco con lo stato SDI, emissione (da scontrino o con righe),
// note di credito, rigenerazione dopo una correzione, anteprima dell'XML.
class VistaFatture : public VistaServer {
    Q_OBJECT

public:
    explicit VistaFatture(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;
    void impostaAnno(int anno) override;

    void impostaFileImpostazioni(const QString& file) { m_impostazioni = file; }   // fatture dei fornitori scartate
    void trova(const QString& id);              // sceglie quella fattura alla prossima lettura
    void apriArchivio(const QString& cerca = {}, const QString& id = {});   // fatture di prima del gestionale
    void nuovaFattura();
    void notaDiCredito();
    void rigenera();
    void mostraXml();
    void bolloTrimestrale();   // riepilogo per l'F24 del commercialista (v_bolli_trimestrali)
    void collegaOpenapi();     // DialogoServizioFatture (Aruba, a mano o da solo) e DialogoOpenapi
    void salvaPerAruba();      // Aruba a mano: file della fattura scelta, da caricare sul sito
    void segnaAruba(const QString& esito);   // caricata, consegnata, scartata, da_caricare
    void caricaFornitori();    // Aruba a mano: fatture dei fornitori scaricate dal sito

signals:
    void controllaFattura(const QString& passivaId);   // fattura di un fornitore appena importata

private:
    void aggiornaPulsanti();
    void caricaStatoSdi();     // riquadro in alto: collegamento Openapi e connettore (stato_sdi)
    void caricaConsumi(const QString& funzione = QStringLiteral("consumi_sdi"));   // credito e richieste del mese

    int m_anno = 0;
    QPushButton* m_nuova = nullptr;
    QLabel* m_notaRosse = nullptr;
    QComboBox* m_filtro = nullptr;
    TabellaServer* m_tabella = nullptr;
    QPushButton* m_nota = nullptr;
    QPushButton* m_rigenera = nullptr;
    QPushButton* m_xml = nullptr;
    QLabel* m_statoSdi = nullptr;
    QPushButton* m_openapi = nullptr;
    QString m_impostazioni;
    QPushButton* m_aruba = nullptr;      // solo con Aruba a mano
    QJsonObject m_sdi;
    QWidget* m_consumi = nullptr;        // riquadri credito / fatture del mese / richieste
    QLabel* m_credito = nullptr;
    QLabel* m_invii = nullptr;
    QProgressBar* m_barraInvii = nullptr;
    QLabel* m_dettaglioInvii = nullptr;
    QLabel* m_richieste = nullptr;
    QLabel* m_notaConsumi = nullptr;     // ora dell'ultima lettura, avvisi
    QPushButton* m_aggiornaConsumi = nullptr;
};

} // namespace mdr
