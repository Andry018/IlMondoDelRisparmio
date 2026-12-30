#pragma once

#include "vistaserver.h"

#include <QJsonObject>
#include <QList>

class QComboBox;
class QLabel;
class QTableWidget;

namespace mdr {

// Barre a coppie, una per mese: l'anno guardato in colore pieno, quello di confronto in grigio.
class GraficoAnni : public QWidget {
    Q_OBJECT

public:
    explicit GraficoAnni(QWidget* parent = nullptr);
    // 12 valori in centesimi per anno; confronto 0 = solo il primo
    void imposta(int anno, const QList<qint64>& valori, int confronto, const QList<qint64>& valoriConfronto);
    QSize minimumSizeHint() const override { return {360, 170}; }

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;

private:
    QRect area() const;

    int m_anno = 0;
    int m_confronto = 0;
    QList<qint64> m_valori;
    QList<qint64> m_valoriConfronto;
    int m_sopra = -1;   // mese sotto il mouse
};

// Linguetta "Confronto anni" di Vendite (rpc incassi_mensili): incassi mese per mese di tutti gli
// anni. L'anno in corso si confronta alla pari, fino allo stesso giorno.
class ConfrontoAnni : public VistaServer {
    Q_OBJECT

public:
    explicit ConfrontoAnni(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;
    void impostaAnno(int anno) override { m_anno = anno; }
    void mostra(const QJsonObject& dati);   // risposta di incassi_mensili (anche per i test)

private:
    void ridisegna();

    int m_anno = 0;   // 0 = quello in corso
    QJsonObject m_dati;
    QComboBox* m_con;
    QLabel* m_titolo;
    QLabel* m_nota;
    GraficoAnni* m_grafico;
    QTableWidget* m_tabella;
};

} // namespace mdr
