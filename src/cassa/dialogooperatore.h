#pragma once

#include "locale/archiviolocale.h"

#include <QDialog>
#include <optional>

namespace mdr {

class OperazioniCassa;

// Chi è alla cassa: si tocca il proprio nome, senza PIN. I nomi sono quelli della copia locale di
// v_operatori_cassa (funziona anche senza rete).
class DialogoOperatore : public QDialog {
    Q_OBJECT

public:
    DialogoOperatore(ArchivioLocale& archivio, QWidget* parent = nullptr);

    std::optional<OperatoreCassa> operatore() const { return m_operatore; }

    // Per i test e l'automazione: come toccare il nome. false se non c'è.
    bool scegli(const QString& nome);

private:
    QList<OperatoreCassa> m_operatori;
    std::optional<OperatoreCassa> m_operatore;
};

// Se la cassa ha operatori (sincronizzati dal server) e nessuno è identificato, chiede chi è; se ce
// n'è uno solo è lui. true = si può procedere (operatore impostato, o cassa senza operatori).
bool assicuraOperatore(QWidget* parent, ArchivioLocale& archivio, OperazioniCassa& operazioni);

} // namespace mdr
