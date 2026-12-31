#pragma once

#include "etichette.h"
#include "vistaserver.h"

#include <QDialog>
#include <QJsonArray>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QPushButton;
class QTableWidget;
class QTabWidget;

namespace mdr {

class FoglioEtichette;

// Etichette prezzi su fogli A4, in due pagine:
// - "Passa i prodotti": si legge un prodotto dopo l'altro col lettore, ognuno prende il suo posto sul
//   foglio (che si vede mentre si riempie) e poi si stampa. L'elenco è solo qui, non sul server.
// - "Da rifare": v_etichette_da_stampare (prezzo cambiato, richieste dal palmare o dalla scheda
//   articolo). Si scelgono, si stampano o si salvano in PDF, poi si segnano come stampate.
// Formato del foglio (pronto o su misura: si scrivono larghezza e altezza), posizione di partenza e linee di taglio valgono per tutte e due.
class VistaEtichette : public VistaServer {
    Q_OBJECT

public:
    explicit VistaEtichette(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;
    std::function<int(QDialog&)> esegui = [](QDialog& d) { return d.exec(); };   // i test rispondono da soli
    void impostaFileImpostazioni(const QString& file);   // ricorda formato e linee di taglio
    void apriDaRifare();

    // Un prodotto letto: prende il prossimo posto; se c'è già aggiunge una copia
    void aggiungiLetto(const QString& articoloId, const Etichetta& e);
    QList<Etichetta> lette() const;    // con le copie

    void mostra(const QJsonArray& righe);
    QList<Etichetta> scelte() const;   // con le copie
    QList<qint64> idScelte() const;

signals:
    void cambiato(int daStampare);

private:
    enum Colonna { Scelta, Codice, Descrizione, Prezzo, Barcode, Motivo, Richiesta, Copie, NumeroColonne };

    struct Letto {
        QString articoloId;
        Etichetta etichetta;
        int copie = 1;
    };
    QWidget* creaPaginaLettura();
    QWidget* creaPaginaDaRifare();
    void leggiProdotto();
    void prossimaLettura();
    void mostraLette();        // rifà la tabella
    void aggiornaFoglio();     // disegno e conto dei posti
    void messaggioLettura(const QString& testo, bool errore = false);
    void stampaLette();
    FormatoEtichette formato() const;
    void impostaSuMisura(const FormatoEtichette& f);
    void scegliMisure();
    void toglieDaRifare();     // quelle lette e stampate non sono più da rifare
    bool salvaInPdf(const QList<Etichetta>& etichette, QLabel* esito);

    void aggiungiArticolo();
    void anteprima();
    void salvaPdf();
    void paginaDiProva();
    void segnaStampate(bool chiedi);
    void aggiornaStato();

    QString m_file;
    QTabWidget* m_pagine;
    QList<Letto> m_lette;
    QStringList m_codaLettura;   // letti più in fretta di quanto risponde il server
    bool m_cerco = false;
    int m_foglioVisto = 0;
    QLineEdit* m_lettore;
    QLabel* m_conto;
    QLabel* m_esito;
    QTableWidget* m_tabellaLette;
    FoglioEtichette* m_foglio;
    QLabel* m_numeroFoglio;
    QPushButton* m_foglioPrima;
    QPushButton* m_foglioDopo;
    QPushButton* m_stampaLette;
    QPushButton* m_pdfLette;
    QPushButton* m_svuota;

    QJsonArray m_righe;
    QLineEdit* m_codice;
    QTableWidget* m_tabella;
    QComboBox* m_formato;           // formati pronti e, per ultimo, quello su misura
    FormatoEtichette m_suMisura = formatoSuMisura(105, 48);
    QSpinBox* m_salta;
    QCheckBox* m_bordi;
    QLabel* m_stato;
};

} // namespace mdr
