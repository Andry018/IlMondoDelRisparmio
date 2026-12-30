#pragma once

#include "vistaserver.h"

class QComboBox;
class QDateEdit;
class QLabel;
class QPushButton;
class QTabWidget;

namespace mdr {

class ConfrontoAnni;
class GraficoBarre;
class GuadagnoVendite;
class MerceFerma;
class TabellaServer;

// Report delle vendite di un periodo (viste v_incassi, v_venduto_reparto_iva, v_venduto_articoli).
// Le viste sono per giorno: i totali del periodo si sommano qui.
class VistaReport : public VistaServer {
    Q_OBJECT

public:
    explicit VistaReport(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;
    // Anno passato: periodo dentro quell'anno, "Tutto l'anno" o un mese al posto di Oggi, Ieri…
    void impostaAnno(int anno) override;
    void giornoNuovo(const QDate& prima, const QDate& oggi) override;
    void impostaPeriodo(const QDate& dal, const QDate& al);
    void mostraScontrini(const QDate& giorno);
    void mostraScontrino(const QJsonObject& scontrino);

signals:
    void articoloRichiesto(const QString& codice);

private:
    QString filtroPeriodo() const;
    void mostraRiepilogo();
    void aggiornaScontrini();   // solo quando la linguetta è aperta: possono essere tanti
    void mostraGrafico(const QJsonArray& incassi);
    void linguettaCambiata();

    QWidget* m_sopra = nullptr;      // periodo e riepilogo: non valgono per confronto e merce ferma
    GraficoBarre* m_grafico = nullptr;
    ConfrontoAnni* m_confronto = nullptr;
    MerceFerma* m_ferma = nullptr;
    GuadagnoVendite* m_guadagno = nullptr;
    QDateEdit* m_dal = nullptr;
    QDateEdit* m_al = nullptr;
    QList<QPushButton*> m_scorciatoie;
    QComboBox* m_mesi = nullptr;
    QTabWidget* m_schede = nullptr;
    TabellaServer* m_scontrini = nullptr;
    QString m_periodoScontrini;   // quello già letto
    int m_anno = 0;
    int m_vendite = -1;           // scontrini contati dal server; -1 = non ancora
    int m_resi = -1;
    int m_richiesta = 0;          // scarta le risposte di un periodo scelto prima
    QLabel* m_riepilogo = nullptr;
    TabellaServer* m_incassi = nullptr;
    TabellaServer* m_reparti = nullptr;
    TabellaServer* m_articoli = nullptr;
};

} // namespace mdr
