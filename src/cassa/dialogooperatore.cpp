#include "dialogooperatore.h"

#include "comune.h"
#include "locale/operazionicassa.h"
#include "tastierino.h"
#include "stile.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QScroller>
#include <QVBoxLayout>

namespace mdr {

DialogoOperatore::DialogoOperatore(ArchivioLocale& archivio, QWidget* parent)
    : QDialog(parent)
{
    for (const auto& o : archivio.operatoriAttivi())
        if (!o.pinHash.isEmpty())   // senza PIN non può entrare
            m_operatori << o;

    setWindowTitle(QStringLiteral("Operatore"));
    setMinimumSize(760, 540);
    auto* layout = new QVBoxLayout(this);
    auto* titolo = new QLabel(QStringLiteral("Chi è alla cassa?"), this);
    titolo->setFont(fontGrande(font(), 18, true));
    layout->addWidget(titolo);
    auto* colonne = new QHBoxLayout;
    layout->addLayout(colonne, 1);

    // I nomi: uno per tasto, a scorrimento se sono tanti
    auto* elenco = new QWidget(this);
    auto* griglia = new QVBoxLayout(elenco);
    griglia->setContentsMargins(0, 0, 0, 0);
    m_nomi = new QButtonGroup(this);
    for (int i = 0; i < m_operatori.size(); ++i) {
        auto* b = new QPushButton(QString(m_operatori[i].nome).replace(QLatin1Char('&'), QStringLiteral("&&")), elenco);
        b->setObjectName("nome_operatore");
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);   // la tastiera scrive sempre il PIN
        b->setMinimumHeight(60);
        b->setFont(fontGrande(font(), 15, true));
        b->setStyleSheet(QStringLiteral("QPushButton { text-align: left; padding: 6px 14px; }"
                                        "QPushButton:checked { background: #1565c0; color: white; }"));
        m_nomi->addButton(b, i);
        griglia->addWidget(b);
    }
    if (m_operatori.isEmpty())
        griglia->addWidget(nota(QStringLiteral("Nessun utente ha un PIN: si imposta in gestione, scheda Operatori."), elenco));
    griglia->addStretch();
    auto* scorri = new QScrollArea(this);
    scorri->setWidgetResizable(true);
    scorri->setFrameShape(QFrame::NoFrame);
    scorri->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scorri->setFocusPolicy(Qt::NoFocus);
    scorri->setWidget(elenco);
    QScroller::grabGesture(scorri->viewport(), QScroller::TouchGesture);
    colonne->addWidget(scorri, 1);

    auto* destra = new QVBoxLayout;
    colonne->addLayout(destra, 1);
    m_pin = new QLineEdit(this);
    m_pin->setObjectName("pin_operatore");
    m_pin->setPlaceholderText(QStringLiteral("PIN"));
    m_pin->setEchoMode(QLineEdit::Password);
    m_pin->setMaxLength(8);
    m_pin->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,8}")), m_pin));
    m_pin->setFont(fontGrande(font(), 20));
    m_pin->setMinimumHeight(52);
    destra->addWidget(m_pin);

    m_errore = new QLabel(this);
    m_errore->setObjectName("errore_operatore");
    m_errore->setStyleSheet(QStringLiteral("color: %1;").arg(coloriAttuali().pericolo.name()));
    m_errore->setFont(fontGrande(font(), 12, true));
    destra->addWidget(m_errore);

    destra->addWidget(new Tastierino({m_pin}, this, 64), 1);

    auto* ok = new QPushButton(QStringLiteral("Entra"), this);
    ok->setObjectName("entra");
    ok->setMinimumHeight(56);
    ok->setFont(fontGrande(font(), 15, true));
    ok->setStyleSheet("QPushButton { background: #2e7d32; color: white; font-weight: bold; }");
    ok->setDefault(true);
    ok->setEnabled(!m_operatori.isEmpty());
    destra->addWidget(ok);

    if (m_operatori.size() == 1)
        m_nomi->button(0)->setChecked(true);
    connect(m_nomi, &QButtonGroup::idClicked, this, [this] {
        m_pin->clear();
        m_errore->clear();
        m_pin->setFocus();
    });
    connect(m_pin, &QLineEdit::textEdited, m_errore, &QLabel::clear);
    connect(ok, &QPushButton::clicked, this, [this] {   // anche con Invio: è il tasto predefinito
        if (verifica())
            accept();
    });
    m_pin->setFocus();
}

bool DialogoOperatore::prova(const QString& nome, const QString& pin)
{
    for (int i = 0; i < m_operatori.size(); ++i)
        if (m_operatori[i].nome.compare(nome, Qt::CaseInsensitive) == 0) {
            m_nomi->button(i)->setChecked(true);
            m_pin->setText(pin);
            return verifica();
        }
    return false;
}

bool DialogoOperatore::verifica()
{
    const int i = m_nomi->checkedId();
    if (i < 0) {
        m_errore->setText(QStringLiteral("Toccare prima il proprio nome"));
        return false;
    }
    if (!ArchivioLocale::verificaPin(m_operatori[i], m_pin->text())) {
        m_errore->setText(QStringLiteral("PIN sbagliato"));
        m_pin->clear();
        m_pin->setFocus();
        return false;
    }
    m_operatore = m_operatori[i];
    return true;
}

bool assicuraOperatore(QWidget* parent, ArchivioLocale& archivio, OperazioniCassa& operazioni)
{
    if (!operazioni.operatore().isNull() || archivio.contaOperatori() == 0)
        return true;
    DialogoOperatore d(archivio, parent);
    if (d.exec() != QDialog::Accepted || !d.operatore())
        return false;
    operazioni.impostaOperatore(d.operatore()->id);
    return true;
}

} // namespace mdr
