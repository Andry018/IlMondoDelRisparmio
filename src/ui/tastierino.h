#pragma once

#include <QList>
#include <QWidget>

class QLineEdit;

namespace mdr {

// Tastierino per il PIN: c'è sempre, anche in gestione, perché sul PC della cassa si lavora solo
// col tocco. Con più campi (PIN e PIN ripetuto) scrive in quello dove sta il cursore. I tasti non
// prendono il fuoco: la tastiera vera, se c'è, funziona insieme.
class Tastierino : public QWidget {
    Q_OBJECT

public:
    explicit Tastierino(QList<QLineEdit*> campi, QWidget* parent = nullptr, int altezzaTasto = 48);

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
};

} // namespace mdr
