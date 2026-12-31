#include "paginaaccesso.h"

#include "comune.h"
#include "stile.h"
#include "tastierino.h"

#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QScroller>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace mdr {

PaginaAccesso::PaginaAccesso(const QStringList& nomi, const QString& ultimo, QWidget* parent)
    : QWidget(parent)
{
    setObjectName("pagina_accesso");
    const auto& colori = coloriAttuali();

    auto* riquadro = new QFrame(this);
    m_riquadro = riquadro;
    riquadro->setObjectName("riquadro_accesso");
    riquadro->setFixedWidth(680);
    riquadro->setStyleSheet(QStringLiteral("#riquadro_accesso { background: %1; border: 1px solid %2; border-radius: 10px; }")
                                .arg(colori.superficie.name(), colori.bordo.name()));
    auto* l = new QVBoxLayout(riquadro);
    l->setContentsMargins(28, 20, 28, 20);
    l->setSpacing(12);

    auto* titolo = new QLabel(QStringLiteral("Mondo del Risparmio"), riquadro);
    titolo->setAlignment(Qt::AlignCenter);
    titolo->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: 700; color: %1;").arg(colori.primario.name()));
    l->addWidget(titolo);

    m_passi = new QStackedWidget(riquadro);
    l->addWidget(m_passi, 1);

    // Primo passo: toccare il proprio nome (a sinistra); l'anno, se ce n'è più di uno, a destra
    m_passoChi = new QWidget(m_passi);
    auto* colonne = new QHBoxLayout(m_passoChi);
    colonne->setContentsMargins(0, 0, 0, 0);
    colonne->setSpacing(24);
    auto* sinistra = new QVBoxLayout;
    m_chi = new QLabel(m_passoChi);
    m_chi->setObjectName("accesso_chi");
    m_chi->setFont(fontGrande(font(), 16, true));
    sinistra->addWidget(m_chi);
    auto* elenco = new QWidget(m_passoChi);
    m_elenco = new QVBoxLayout(elenco);
    m_elenco->setContentsMargins(0, 0, 0, 0);
    m_elenco->setSpacing(10);
    auto* scorri = new QScrollArea(m_passoChi);
    scorri->setWidgetResizable(true);
    scorri->setFrameShape(QFrame::NoFrame);
    scorri->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scorri->setFocusPolicy(Qt::NoFocus);
    scorri->setWidget(elenco);
    elenco->setAutoFillBackground(false);   // si vede il fondo del riquadro
    scorri->viewport()->setAutoFillBackground(false);
    QScroller::grabGesture(scorri->viewport(), QScroller::TouchGesture);
    sinistra->addWidget(scorri, 1);
    auto* altro = new QPushButton(QStringLiteral("Altro nome…"), m_passoChi);
    altro->setObjectName("accesso_altro_nome");
    altro->setFocusPolicy(Qt::NoFocus);
    altro->setAutoDefault(false);
    altro->setMinimumHeight(48);
    sinistra->addWidget(altro);
    colonne->addLayout(sinistra, 1);
    m_tastiNomi = new QButtonGroup(this);

    // Seconda colonna: l'anno da guardare
    m_colonnaAnni = new QWidget(m_passoChi);
    m_colonnaAnni->setObjectName("accesso_anni");
    m_colonnaAnni->setFixedWidth(150);
    auto* anni = new QVBoxLayout(m_colonnaAnni);
    anni->setContentsMargins(0, 0, 0, 0);
    auto* quale = new QLabel(QStringLiteral("Anno"), m_colonnaAnni);
    quale->setFont(fontGrande(font(), 14, true));
    anni->addWidget(quale);
    auto* listaAnni = new QWidget(m_colonnaAnni);
    m_elencoAnni = new QVBoxLayout(listaAnni);
    m_elencoAnni->setContentsMargins(0, 0, 0, 0);
    m_elencoAnni->setSpacing(6);
    auto* scorriAnni = new QScrollArea(m_colonnaAnni);
    scorriAnni->setWidgetResizable(true);
    scorriAnni->setFrameShape(QFrame::NoFrame);
    scorriAnni->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scorriAnni->setFocusPolicy(Qt::NoFocus);
    scorriAnni->setWidget(listaAnni);
    listaAnni->setAutoFillBackground(false);
    scorriAnni->viewport()->setAutoFillBackground(false);
    QScroller::grabGesture(scorriAnni->viewport(), QScroller::TouchGesture);
    anni->addWidget(scorriAnni, 1);
    m_notaAnno = nota(QString(), m_colonnaAnni);
    m_notaAnno->setObjectName("accesso_nota_anno");
    m_notaAnno->setWordWrap(true);
    anni->addWidget(m_notaAnno);
    colonne->addWidget(m_colonnaAnni);
    m_tastiAnni = new QButtonGroup(this);
    m_colonnaAnni->hide();
    m_passi->addWidget(m_passoChi);

    // Un nome che questo PC non conosce ancora
    m_passoNome = new QWidget(m_passi);
    auto* pn = new QVBoxLayout(m_passoNome);
    pn->setContentsMargins(0, 0, 0, 0);
    pn->setSpacing(10);
    auto* come = new QLabel(QStringLiteral("Scrivi il tuo nome"), m_passoNome);
    come->setFont(fontGrande(font(), 14, true));
    pn->addWidget(come);
    m_nome = new QLineEdit(m_passoNome);
    m_nome->setObjectName("accesso_nome");
    m_nome->setPlaceholderText(QStringLiteral("es. Mario"));
    m_nome->setMinimumHeight(48);
    m_nome->setFont(fontGrande(font(), 16));
    pn->addWidget(m_nome);
    pn->addWidget(new TastieraLettere(m_nome, m_passoNome), 1);
    auto* sotto = new QHBoxLayout;
    m_tornaElenco = new QPushButton(QStringLiteral("Indietro"), m_passoNome);
    m_tornaElenco->setObjectName("accesso_indietro");
    m_avanti = new QPushButton(QStringLiteral("Entra"), m_passoNome);
    m_avanti->setObjectName("accesso_avanti");
    for (auto* b : {m_tornaElenco, m_avanti}) {
        b->setMinimumHeight(52);
        b->setAutoDefault(false);
        b->setFont(fontGrande(font(), 14, true));
        sotto->addWidget(b, 1);
    }
    m_avanti->setDefault(true);
    pn->addLayout(sotto);
    m_passi->addWidget(m_passoNome);

    m_esito = new QLabel(riquadro);
    m_esito->setObjectName("accesso_esito");
    m_server = new QLabel(riquadro);
    m_server->setObjectName("accesso_server");
    for (auto* e : {m_esito, m_server}) {
        e->setAlignment(Qt::AlignCenter);
        e->setWordWrap(true);
        e->setTextFormat(Qt::PlainText);
        e->hide();
        l->addWidget(e);
    }
    m_esito->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(colori.pericolo.name()));

    auto* impostazioni = new QPushButton(QStringLiteral("Impostazioni del server…"), this);
    impostazioni->setObjectName("accesso_impostazioni");
    impostazioni->setAutoDefault(false);
    impostazioni->setFocusPolicy(Qt::NoFocus);
    impostazioni->setToolTip(QStringLiteral("Solo se il server non si trova o ha cambiato indirizzo"));

    auto* tutto = new QVBoxLayout(this);
    tutto->addStretch(2);
    tutto->addWidget(riquadro, 0, Qt::AlignHCenter);
    tutto->addStretch(3);
    auto* fondo = new QHBoxLayout;
    fondo->addStretch();
    fondo->addWidget(impostazioni);
    tutto->addLayout(fondo);

    connect(m_nome, &QLineEdit::textChanged, this, [this] {
        segnaNome();
        aggiornaTasto();
    });
    connect(m_nome, &QLineEdit::returnPressed, this, &PaginaAccesso::nomeScritto);
    connect(m_avanti, &QPushButton::clicked, this, &PaginaAccesso::nomeScritto);
    connect(altro, &QPushButton::clicked, this, &PaginaAccesso::scriviNome);
    connect(m_tornaElenco, &QPushButton::clicked, this, [this] {
        m_nome->setText(m_nomi.value(0));
        prepara();
    });
    connect(impostazioni, &QPushButton::clicked, this, &PaginaAccesso::impostazioniRichieste);
    impostaNomi(nomi, ultimo);
    prepara();
}

void PaginaAccesso::impostaNomi(const QStringList& nomi, const QString& ultimo)
{
    m_noti = nomi;
    mostraNomi(nomi, ultimo);
}

void PaginaAccesso::mostraNomi(const QStringList& nomi, const QString& scelto)
{
    m_nomi = nomi;
    const auto vecchi = m_tastiNomi->buttons();
    for (auto* b : vecchi) {
        m_tastiNomi->removeButton(b);
        delete b;
    }
    while (auto* voce = m_elenco->takeAt(0))
        delete voce;
    for (int i = 0; i < m_nomi.size(); ++i) {
        auto* b = new QPushButton(QString(m_nomi[i]).replace(QLatin1Char('&'), QStringLiteral("&&")), m_elenco->parentWidget());
        b->setObjectName("accesso_persona");
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoDefault(false);
        b->setMinimumHeight(68);
        b->setFont(fontGrande(font(), 17, true));
        b->setStyleSheet(QStringLiteral("QPushButton { text-align: left; padding: 6px 18px; }"
                                        "QPushButton:checked { background: #1565c0; color: white; }"));
        m_tastiNomi->addButton(b, i);
        m_elenco->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, nome = m_nomi[i]] {
            m_nome->setText(nome);
            entra();
        });
    }
    m_elenco->addStretch();
    m_tornaElenco->setVisible(!m_nomi.isEmpty());
    m_nome->setText(scelto);
    segnaNome();
    aggiornaTasto();
}

void PaginaAccesso::impostaAnni(const QList<int>& anni)
{
    if (anni == m_anni)
        return;
    m_anni = anni;
    const auto vecchi = m_tastiAnni->buttons();
    for (auto* b : vecchi) {
        m_tastiAnni->removeButton(b);
        delete b;
    }
    while (auto* voce = m_elencoAnni->takeAt(0))
        delete voce;
    for (const int a : anni) {
        auto* b = new QPushButton(QString::number(a), m_elencoAnni->parentWidget());
        b->setObjectName(QStringLiteral("accesso_anno_%1").arg(a));
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoDefault(false);
        b->setMinimumHeight(42);
        b->setFont(fontGrande(font(), 14, true));
        b->setStyleSheet(QStringLiteral("QPushButton:checked { background: #1565c0; color: white; }"));
        m_tastiAnni->addButton(b, a);
        m_elencoAnni->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, a] { scegliAnno(a); });
    }
    m_elencoAnni->addStretch();
    const bool scelta = anni.size() > 1;
    m_colonnaAnni->setVisible(scelta);
    m_riquadro->setFixedWidth(scelta ? 880 : 680);   // sta sullo schermo della cassa (1024)
    scegliAnno(anni.value(0));
}

int PaginaAccesso::anno() const
{
    const int a = m_tastiAnni->checkedId();
    return a <= 0 || a == m_anni.value(0) ? 0 : a;
}

void PaginaAccesso::scegliAnno(int anno)
{
    if (auto* b = m_tastiAnni->button(anno ? anno : m_anni.value(0)))
        b->setChecked(true);
    m_notaAnno->setText(this->anno() ? QStringLiteral("Solo da guardare: non si cambia niente") : QStringLiteral("Anno in corso"));
}

void PaginaAccesso::segnaNome()
{
    const QString nome = m_nome->text().trimmed();
    m_tastiNomi->setExclusive(false);
    for (auto* b : m_tastiNomi->buttons())
        b->setChecked(!nome.isEmpty() && m_nomi.value(m_tastiNomi->id(b)).compare(nome, Qt::CaseInsensitive) == 0);
    m_tastiNomi->setExclusive(true);
}

void PaginaAccesso::scriviNome()
{
    m_nome->clear();
    m_esito->hide();
    m_passi->setCurrentWidget(m_passoNome);
    m_nome->setFocus();
}

void PaginaAccesso::nomeScritto()
{
    const QString nome = m_nome->text().simplified();
    if (nome.isEmpty())
        return;
    m_nome->setText(nome);
    entra();
}

void PaginaAccesso::prepara()
{
    m_inCorso = false;
    m_esito->hide();
    const bool scrivere = m_nomi.isEmpty();
    m_passi->setCurrentWidget(scrivere ? m_passoNome : m_passoChi);
    if (scrivere)
        m_nome->setFocus();
    else
        setFocus();   // Invio: keyPressEvent
    aggiornaTasto();
}

void PaginaAccesso::mostraServer(Server stato, const QString& testo)
{
    m_inAvvio = stato == Server::InAvvio;
    const QString riga = !testo.isEmpty()          ? testo
                         : m_inAvvio               ? QStringLiteral("Il server del negozio si sta avviando, attendere…")
                         : stato == Server::Assente ? QStringLiteral("Il server non risponde: il PC del server è acceso?")
                                                   : QString();
    m_server->setText(riga);
    m_server->setVisible(!riga.isEmpty());
    aggiornaTasto();
}

void PaginaAccesso::mostraErrore(const QString& testo)
{
    prepara();
    m_esito->setText(testo);
    m_esito->show();
}

void PaginaAccesso::entra()
{
    const QString nome = m_nome->text().simplified();
    if (m_inCorso || m_inAvvio || nome.isEmpty())
        return;
    m_inCorso = true;
    m_esito->hide();
    aggiornaTasto();
    emit accessoRichiesto(nome);
}

void PaginaAccesso::keyPressEvent(QKeyEvent* evento)
{
    if ((evento->key() == Qt::Key_Return || evento->key() == Qt::Key_Enter) && m_passi->currentWidget() == m_passoChi)
        entra();
    else
        QWidget::keyPressEvent(evento);
}

void PaginaAccesso::aggiornaTasto()
{
    const bool pronto = !m_inCorso && !m_inAvvio;
    m_chi->setText(m_inCorso ? QStringLiteral("Accesso in corso…") : QStringLiteral("Tocca il tuo nome"));
    m_avanti->setText(m_inCorso ? QStringLiteral("Accesso in corso…") : QStringLiteral("Entra"));
    m_avanti->setEnabled(pronto && !m_nome->text().trimmed().isEmpty());
    for (auto* b : m_tastiNomi->buttons())
        b->setEnabled(pronto);
}

} // namespace mdr
