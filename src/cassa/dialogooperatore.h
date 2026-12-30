#pragma once

#include "locale/archiviolocale.h"

#include <QDialog>
#include <optional>

class QButtonGroup;
class QLabel;
class QLineEdit;

namespace mdr {

class OperazioniCassa;

// Chi è alla cassa: si tocca il proprio nome e si scrive il PIN con il tastierino. Il PIN si
// verifica sulla copia locale di v_operatori_cassa (funziona anche senza rete).
class DialogoOperatore : public QDialog {
    Q_OBJECT

public:
    DialogoOperatore(ArchivioLocale& archivio, QWidget* parent = nullptr);

    std::optional<OperatoreCassa> operatore() const { return m_operatore; }

    // Per i test e l'automazione: come toccare il nome e scrivere il PIN.
    bool prova(const QString& nome, const QString& pin);

private:
    bool verifica();

    QList<OperatoreCassa> m_operatori;
    QButtonGroup* m_nomi = nullptr;   // id = posizione in m_operatori
    QLineEdit* m_pin = nullptr;
    QLabel* m_errore = nullptr;
    std::optional<OperatoreCassa> m_operatore;
};

// Se la cassa ha operatori (sincronizzati dal server) e nessuno è identificato, chiede nome e
// PIN. true = si può procedere (operatore impostato, o cassa senza operatori).
bool assicuraOperatore(QWidget* parent, ArchivioLocale& archivio, OperazioniCassa& operazioni);

} // namespace mdr
