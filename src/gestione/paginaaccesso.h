#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>

class QButtonGroup;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace mdr {

// Prima schermata di mdr-gestione quando c'è un server, a tutta finestra: si tocca il proprio nome
// e si scrive il PIN col tastierino. Le schede compaiono solo dopo l'accesso (FinestraGestione).
// Si ripete a ogni apertura del programma. Funziona solo col tocco (PC della cassa): il nome che
// non c'è ancora si scrive con le lettere sullo schermo.
class PaginaAccesso : public QWidget {
    Q_OBJECT

public:
    enum class Server { Ignoto, InAvvio, Risponde, Assente };

    // nomi: chi può entrare, per quanto ne sa questo PC. ultimo: già scelto
    PaginaAccesso(const QStringList& nomi, const QString& ultimo, QWidget* parent = nullptr);

    void impostaNomi(const QStringList& nomi, const QString& ultimo);
    // Anni da consultare, dal più recente: il primo è quello in corso, già scelto a ogni accesso.
    // Con un anno solo la colonna non c'è.
    void impostaAnni(const QList<int>& anni);
    int anno() const;                                           // 0 = anno in corso
    void scegliAnno(int anno);                                  // 0 = quello in corso
    void prepara();                                             // PIN vuoto, cursore al posto giusto
    void mostraServer(Server stato, const QString& testo = {}); // riga sullo stato del server
    void mostraErrore(const QString& testo);                    // accesso non riuscito: si riprova

signals:
    void accessoRichiesto(const QString& nome, const QString& pin);
    void impostazioniRichieste();

private:
    void entra();
    void aggiornaTasto();
    void scriviNome();      // lettere sullo schermo per un nome che non è nell'elenco
    void nomeScritto();
    void mostraNomi(const QStringList& nomi, const QString& scelto);
    void segnaNome();       // il tasto premuto è quello del nome attuale

    QFrame* m_riquadro;
    QWidget* m_colonnaAnni;
    QVBoxLayout* m_elencoAnni;
    QButtonGroup* m_tastiAnni;   // id = anno
    QLabel* m_notaAnno;
    QList<int> m_anni;
    QStackedWidget* m_passi;     // nome e PIN | lettere
    QWidget* m_passoPin;
    QWidget* m_passoNome;
    QVBoxLayout* m_elenco;
    QButtonGroup* m_tastiNomi;
    QStringList m_noti;          // quelli dati da FinestraGestione
    QStringList m_nomi;          // sui tasti: anche l'ultimo scritto a mano
    QLineEdit* m_nome;
    QLineEdit* m_pin;
    QLabel* m_chi;
    QPushButton* m_entra;
    QPushButton* m_avanti;
    QPushButton* m_tornaElenco;
    QLabel* m_esito;
    QLabel* m_server;
    bool m_inCorso = false;
    bool m_inAvvio = false;
};

} // namespace mdr
