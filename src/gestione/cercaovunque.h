#pragma once

#include "locale/clientserver.h"

#include <QDate>
#include <QJsonObject>
#include <QWidget>

class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QTimer;

namespace mdr {

// Casella sopra le schede (F3): articoli, clienti, fornitori, fatture, scontrini (rpc cerca_ovunque).
// I risultati compaiono sotto, sopra la pagina aperta. Una data ("12/03/2025") apre gli scontrini
// di quel giorno. Il lettore di barcode funziona: Invio subito dopo il codice apre l'articolo.
class CercaOvunque : public QWidget {
    Q_OBJECT

public:
    // sopra: dove disegnare i risultati (deve contenere anche questa casella)
    CercaOvunque(ClientServer& client, QWidget* sopra, QWidget* parent = nullptr);
    void mostra(const QJsonObject& trovati);   // risposta di cerca_ovunque (anche per i test)
    void pulisci();
    void vaiAllaCasella();
    static QDate giornoScritto(const QString& testo, const QDate& oggi = QDate::currentDate());

signals:
    // "articolo", "cliente", "fornitore", "fattura", "scontrino" con la riga trovata; "giorno" con {"giorno"}
    void scelto(const QString& tipo, const QJsonObject& riga);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void cerca();
    void apri(QListWidgetItem* voce);
    void aggiungi(const QString& titolo, const QString& tipo, const QString& icona, const QList<QPair<QString, QJsonObject>>& voci);
    void posiziona();
    void messaggio(const QString& testo);

    ClientServer& m_client;
    QLineEdit* m_testo;
    QListWidget* m_lista;
    QTimer* m_ritardo;
    int m_richiesta = 0;
    QString m_cercato;        // testo dei risultati mostrati
    bool m_apriPrimo = false;  // Invio premuto prima della risposta
};

} // namespace mdr
