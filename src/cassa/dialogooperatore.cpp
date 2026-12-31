#include "dialogooperatore.h"

#include "comune.h"
#include "locale/operazionicassa.h"
#include "stile.h"

#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScroller>
#include <QVBoxLayout>

namespace mdr {

DialogoOperatore::DialogoOperatore(ArchivioLocale& archivio, QWidget* parent)
    : QDialog(parent)
    , m_operatori(archivio.operatoriAttivi())
{
    setWindowTitle(QStringLiteral("Operatore"));
    setMinimumSize(640, 460);
    auto* layout = new QVBoxLayout(this);
    auto* titolo = new QLabel(QStringLiteral("Chi è alla cassa?"), this);
    titolo->setFont(fontGrande(font(), 18, true));
    layout->addWidget(titolo);

    // I nomi: uno per tasto su due colonne, a scorrimento se sono tanti
    auto* elenco = new QWidget(this);
    auto* griglia = new QGridLayout(elenco);
    griglia->setContentsMargins(0, 0, 0, 0);
    griglia->setSpacing(10);
    for (int i = 0; i < m_operatori.size(); ++i) {
        auto* b = new QPushButton(QString(m_operatori[i].nome).replace(QLatin1Char('&'), QStringLiteral("&&")), elenco);
        b->setObjectName("nome_operatore");
        b->setAutoDefault(false);   // il lettore finisce con Invio: non deve scegliere qualcuno da solo
        b->setFocusPolicy(Qt::NoFocus);
        b->setMinimumHeight(76);
        b->setFont(fontGrande(font(), 16, true));
        griglia->addWidget(b, i / 2, i % 2);
        connect(b, &QPushButton::clicked, this, [this, i] {
            m_operatore = m_operatori[i];
            accept();
        });
    }
    if (m_operatori.isEmpty())
        griglia->addWidget(nota(QStringLiteral("Nessun utente: si creano in gestione, scheda Operatori."), elenco), 0, 0);
    griglia->setRowStretch(int(m_operatori.size() + 1) / 2 + 1, 1);
    griglia->setColumnStretch(0, 1);
    griglia->setColumnStretch(1, 1);
    auto* scorri = new QScrollArea(this);
    scorri->setWidgetResizable(true);
    scorri->setFrameShape(QFrame::NoFrame);
    scorri->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scorri->setFocusPolicy(Qt::NoFocus);
    scorri->setWidget(elenco);
    QScroller::grabGesture(scorri->viewport(), QScroller::TouchGesture);
    layout->addWidget(scorri, 1);

    auto* chiudi = new QPushButton(QStringLiteral("Torna alla cassa"), this);
    chiudi->setAutoDefault(false);
    chiudi->setMinimumHeight(52);
    connect(chiudi, &QPushButton::clicked, this, &QDialog::reject);
    layout->addWidget(chiudi);
}

bool DialogoOperatore::scegli(const QString& nome)
{
    const auto tasti = findChildren<QPushButton*>(QStringLiteral("nome_operatore"));
    for (int i = 0; i < m_operatori.size() && i < tasti.size(); ++i)
        if (m_operatori[i].nome.compare(nome, Qt::CaseInsensitive) == 0) {
            tasti[i]->click();
            return true;
        }
    return false;
}

bool assicuraOperatore(QWidget* parent, ArchivioLocale& archivio, OperazioniCassa& operazioni)
{
    if (!operazioni.operatore().isNull() || archivio.contaOperatori() == 0)
        return true;
    if (const auto tutti = archivio.operatoriAttivi(); tutti.size() == 1) {
        operazioni.impostaOperatore(tutti.first().id);
        return true;
    }
    DialogoOperatore d(archivio, parent);
    if (d.exec() != QDialog::Accepted || !d.operatore())
        return false;
    operazioni.impostaOperatore(d.operatore()->id);
    return true;
}

} // namespace mdr
