#pragma once

#include <QList>
#include <QWidget>

class QLineEdit;

namespace mdr {

// Tastierino per il PIN: c'è sempre, anche in gestione, perché sul PC della cassa si lavora solo
// col tocco. Con "virgola" c'è anche il tasto per i decimali (sconti). Con più campi (PIN e PIN ripetuto) scrive in quello dove sta il cursore. I tasti non
// prendono il fuoco: la tastiera vera, se c'è, funziona insieme.
class Tastierino : public QWidget {
    Q_OBJECT

public:
    explicit Tastierino(QList<QLineEdit*> campi, QWidget* parent = nullptr, int altezzaTasto = 48, bool virgola = false);

private:
    QLineEdit* campo() const;

    QList<QLineEdit*> m_campi;
    QLineEdit* m_ultimo = nullptr;
};

// Lettere per scrivere un nome senza tastiera: maiuscola a inizio parola.
class TastieraLettere : public QWidget {
    Q_OBJECT

public:
    explicit TastieraLettere(QLineEdit* campo, QWidget* parent = nullptr);
    // Con più campi scrive nell'ultimo dove è stato il cursore
    explicit TastieraLettere(QList<QLineEdit*> campi, QWidget* parent = nullptr, bool numeri = false);

private:
    QList<QLineEdit*> m_campi;
    QLineEdit* m_ultimo = nullptr;
};

} // namespace mdr
