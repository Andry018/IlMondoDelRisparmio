#include "tastierino.h"

#include "comune.h"

#include <QApplication>
#include <QGridLayout>
#include <QLineEdit>
#include <QPushButton>

namespace mdr {

namespace {

QPushButton* tasto(const QString& testo, const QString& nome, int punti, QSize minimo, QWidget* parent)
{
    auto* b = new QPushButton(testo, parent);
    b->setObjectName(nome);
    b->setFocusPolicy(Qt::NoFocus);
    b->setAutoDefault(false);
    b->setMinimumSize(minimo);
    b->setFont(fontGrande(b->font(), punti, true));
    return b;
}

} // namespace

Tastierino::Tastierino(QList<QLineEdit*> campi, QWidget* parent, int altezzaTasto)
    : QWidget(parent)
    , m_campi(std::move(campi))
    , m_ultimo(m_campi.value(0))
{
    setObjectName("tastierino");
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* ora) {
        if (auto* c = qobject_cast<QLineEdit*>(ora); c && m_campi.contains(c))
            m_ultimo = c;
    });
    auto* griglia = new QGridLayout(this);
    griglia->setContentsMargins(0, 0, 0, 0);
    griglia->setSpacing(6);
    const QStringList tasti = {"7", "8", "9", "4", "5", "6", "1", "2", "3", "C", "0", QStringLiteral("←")};
    for (int i = 0; i < tasti.size(); ++i) {
        const QString t = tasti[i];
        const QString nome = t == QLatin1String("C")       ? QStringLiteral("pin_cancella")
                             : t == QStringLiteral("←")    ? QStringLiteral("pin_indietro")
                                                           : QStringLiteral("pin_%1").arg(t);
        auto* b = tasto(t, nome, 18, QSize(72, altezzaTasto), this);
        griglia->addWidget(b, i / 3, i % 3);
        connect(b, &QPushButton::clicked, this, [this, t] {
            auto* c = campo();
            if (!c || !c->isEnabled())
                return;
            if (t == QLatin1String("C"))
                c->clear();
            else if (t == QStringLiteral("←"))
                c->backspace();
            else
                c->insert(t);
            c->setFocus();
        });
    }
}

QLineEdit* Tastierino::campo() const
{
    return m_ultimo;
}

TastieraLettere::TastieraLettere(QLineEdit* campo, QWidget* parent)
    : QWidget(parent)
{
    setObjectName("tastiera_lettere");
    auto* griglia = new QGridLayout(this);
    griglia->setContentsMargins(0, 0, 0, 0);
    griglia->setSpacing(4);
    const QStringList righe = {QStringLiteral("QWERTYUIOP"), QStringLiteral("ASDFGHJKL'"), QStringLiteral("ZXCVBNMÀÈÌ")};
    const QSize minimo(54, 48);
    for (int r = 0; r < righe.size(); ++r)
        for (int c = 0; c < righe[r].size(); ++c) {
            const QString lettera = righe[r].mid(c, 1);
            auto* b = tasto(lettera, QStringLiteral("lettera_%1").arg(lettera), 14, minimo, this);
            griglia->addWidget(b, r, c);
            connect(b, &QPushButton::clicked, campo, [campo, lettera] {
                const int p = campo->hasSelectedText() ? campo->selectionStart() : campo->cursorPosition();
                const bool inizio = p == 0 || campo->text().at(p - 1).isSpace();
                campo->insert(inizio ? lettera : lettera.toLower());
                campo->setFocus();
            });
        }
    auto* cancella = tasto(QStringLiteral("Cancella"), QStringLiteral("lettera_cancella"), 12, minimo, this);
    auto* spazio = tasto(QStringLiteral("Spazio"), QStringLiteral("lettera_spazio"), 12, minimo, this);
    auto* indietro = tasto(QStringLiteral("←"), QStringLiteral("lettera_indietro"), 14, minimo, this);
    connect(cancella, &QPushButton::clicked, campo, &QLineEdit::clear);
    connect(spazio, &QPushButton::clicked, campo, [campo] { campo->insert(QStringLiteral(" ")); });
    connect(indietro, &QPushButton::clicked, campo, [campo] { campo->backspace(); });
    griglia->addWidget(cancella, 3, 0, 1, 2);
    griglia->addWidget(spazio, 3, 2, 1, 6);
    griglia->addWidget(indietro, 3, 8, 1, 2);
}

} // namespace mdr
