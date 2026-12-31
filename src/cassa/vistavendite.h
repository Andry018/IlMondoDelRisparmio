#pragma once

#include "cambiomerce.h"

#include "locale/operazionicassa.h"

#include <QDialog>
#include <QWidget>
#include <functional>
#include <optional>

class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace mdr {

// Scontrini di questa cassa, in grande per il touch: a sinistra l'elenco, a destra i prodotti di quello
// scelto, sotto i tasti (annulla, fattura, cambio, reso).
class VistaVendite : public QWidget {
    Q_OBJECT

public:
    VistaVendite(ArchivioLocale& archivio, OperazioniCassa& operazioni, QWidget* parent = nullptr);

    void aggiorna();
    // Dai tasti della cassa: istruzioni in grande, campo pronto per il lettore e sotto un tasto solo,
    // quello giusto. Scegli: scontrino letto alla cassa, coi tasti Reso e Cambio.
    enum class Scopo { Niente, Scegli, Reso, Cambio, Fattura };
    std::optional<Scopo> chiediResoCambio();   // finestra «Reso o cambio?»; vuoto = lasciato perdere
    void prepara(Scopo scopo);
    void finePreparazione();
    void reso();     // reso dello scontrino scelto (finestra guidata): si rendono i soldi
    void cambio();   // cambio merce: si sceglie cosa torna indietro, i prodotti nuovi si passano alla cassa
    void cerca(const QString& testo);   // come scriverlo (o leggerlo col lettore) nel campo

    // Apre le finestre (exec); sostituibile nei test per toccare i tasti della finestra di reso.
    std::function<int(QDialog&)> esegui = [](QDialog& d) { return d.exec(); };

signals:
    void documentoEmesso();
    void finito();   // reso o fattura chiesti dalla cassa conclusi, oppure "Torna alla cassa"
    void fatturaRichiesta(const QUuid& vendita);
    void cambioScelto(const CambioMerce& cambio);

private:
    // Scontrini da mostrare: quelli del giorno, o quelli trovati (di qualsiasi giorno)
    QList<VenditaLocale> trova(const QString& testo);
    void mostraTotali();
    void mostraDettaglio();
    void mostraTasti();
    void invio();   // Invio nel campo (lo manda il lettore): con uno scontrino solo si va avanti
    void annulla();
    QUuid articoloDaCodice(const QString& codice) const;
    std::optional<VenditaLocale> selezionata() const;
    std::optional<VenditaLocale> rendibile();   // scontrino scelto, con ancora qualcosa da rendere

    ArchivioLocale& m_archivio;
    OperazioniCassa& m_op;
    QList<VenditaLocale> m_vendite;   // una per riga dell'elenco
    Scopo m_scopo = Scopo::Niente;
    QUuid m_articolo;                 // prodotto cercato: nel reso parte già con uno
    QString m_avviso;                 // ricerca senza risultati

    QDateEdit* m_giorno = nullptr;
    QLineEdit* m_cerca = nullptr;
    QLabel* m_titoloElenco = nullptr;
    QTableWidget* m_tabella = nullptr;
    QTableWidget* m_dettaglio = nullptr;
    QLabel* m_intestazione = nullptr;
    QLabel* m_sotto = nullptr;        // giorno, pagamento, stato
    QLabel* m_totale = nullptr;
    QLabel* m_totali = nullptr;
    QWidget* m_numeri = nullptr;      // tastierino per scrivere il numero col dito
    QWidget* m_guida = nullptr;       // istruzioni, visibili solo venendo dai tasti della cassa
    QLabel* m_istruzioni = nullptr;
    QPushButton* m_fattura = nullptr;
    QPushButton* m_annulla = nullptr;
    QPushButton* m_reso = nullptr;
    QPushButton* m_cambio = nullptr;
};

} // namespace mdr
