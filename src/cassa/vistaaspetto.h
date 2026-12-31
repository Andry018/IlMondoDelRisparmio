#pragma once

#include "aspettocassa.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QListWidget;
class QTableWidget;

namespace mdr {

class ArchivioLocale;
class EditorLinguette;

// Scheda "Aspetto" della cassa: tema, dimensione del testo, posizione del tastierino, tasti
// reparto e tasti rapidi. "Salva" applica subito e scrive nel file della postazione.
class VistaAspetto : public QWidget {
    Q_OBJECT

public:
    VistaAspetto(ArchivioLocale& archivio, AspettoCassa aspetto, QWidget* parent = nullptr);

    void mostra(const AspettoCassa& aspetto);   // ricarica i campi (anche dopo una sincronizzazione)
    AspettoCassa aspettoScelto() const;          // quello dei campi, non ancora salvato

signals:
    void aspettoCambiato(const AspettoCassa& aspetto);
    void personalizza();   // "Personalizza la schermata della cassa…"

private:
    enum Colonna { Etichetta, Codice, Articolo, Colore, Prezzo, Pagina, NumeroColonne };
    TastoRapido tastoDellaRiga(int riga) const;

    void aggiungiRiga(const TastoRapido& t);
    void controllaRiga(int riga);
    void sposta(int verso);
    void salva();
    void segnaStile();   // accende il tasto dello stile scelto

    ArchivioLocale& m_archivio;
    AspettoCassa m_salvato;
    QComboBox* m_schermata = nullptr;
    QPushButton* m_personalizza = nullptr;
    QComboBox* m_tema;
    QList<QPushButton*> m_stili;
    QComboBox* m_testo;
    QCheckBox* m_cliente;
    QComboBox* m_blocco;
    QComboBox* m_pulisci;
    QLineEdit* m_messaggioCliente;
    QListWidget* m_reparti;
    QTableWidget* m_rapidi;
    EditorLinguette* m_linguette;
    QLabel* m_stato;
};

} // namespace mdr
