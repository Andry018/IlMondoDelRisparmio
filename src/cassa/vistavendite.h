#pragma once

#include "locale/operazionicassa.h"

#include <QDialog>
#include <QWidget>
#include <functional>

class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace mdr {

// Giornale delle vendite di questa cassa: consultazione, annullo e reso.
class VistaVendite : public QWidget {
    Q_OBJECT

public:
    VistaVendite(ArchivioLocale& archivio, OperazioniCassa& operazioni, QWidget* parent = nullptr);

    void aggiorna();
    // Dai tasti Reso e Fattura della cassa: scontrini di oggi, istruzioni in vista, campo pronto per il lettore
    enum class Scopo { Reso, Fattura };
    void prepara(Scopo scopo);
    void finePreparazione();
    void reso();     // reso dello scontrino scelto (finestra guidata)
    void filtra();   // ricerca per numero di documento o barcode di un articolo

    // Apre le finestre (exec); sostituibile nei test per toccare i tasti della finestra di reso.
    std::function<int(QDialog&)> esegui = [](QDialog& d) { return d.exec(); };

signals:
    void documentoEmesso();
    void finito();   // reso o fattura chiesti dalla cassa conclusi, oppure "Torna alla cassa"
    void fatturaRichiesta(const QUuid& vendita);

private:
    void mostraDettaglio();
    void annulla();
    std::optional<VenditaLocale> selezionata() const;

    ArchivioLocale& m_archivio;
    OperazioniCassa& m_op;
    QList<VenditaLocale> m_vendite;

    QDateEdit* m_giorno = nullptr;
    QLineEdit* m_cerca = nullptr;
    QTableWidget* m_tabella = nullptr;
    QTableWidget* m_dettaglio = nullptr;
    QLabel* m_intestazione = nullptr;
    QLabel* m_totali = nullptr;
    QWidget* m_guida = nullptr;   // istruzioni, visibili solo dai tasti Reso e Fattura della cassa
    QLabel* m_istruzioni = nullptr;
    QPushButton* m_fattura = nullptr;
    QPushButton* m_annulla = nullptr;
    QPushButton* m_reso = nullptr;
};

} // namespace mdr
