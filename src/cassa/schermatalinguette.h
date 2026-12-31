#pragma once

#include "aspettocassa.h"
#include "core/carrello.h"

#include <QHash>
#include <QList>
#include <QPushButton>
#include <QWidget>

class QFrame;
class QHBoxLayout;
class QLabel;
class QScrollArea;
class QStackedWidget;
class QTextEdit;
class QVBoxLayout;

namespace mdr {

// La scritta di un tasto su più righe (al massimo tre) di tante lettere
QString testoSuRighe(const QString& testo, int lettere);

// Carattere a larghezza fissa, come sulla carta dello scontrino
QString carattereScontrino();

// Etichetta di una pagina, come le linguette di un raccoglitore: sopra i tasti (orizzontale) o sul
// lato destro (scritta in verticale). Ognuna ha il suo colore, quella aperta è unita alla pagina.
class Linguetta : public QPushButton {
    Q_OBJECT
public:
    Linguetta(const QString& testo, const QColor& colore, bool verticale, QWidget* parent);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;   // con tante linguette si stringono: la scritta rimpicciolisce
    void imposta(const QString& testo, const QColor& colore, bool verticale);

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QColor m_colore;
    bool m_verticale;
};

// Schermata di vendita a linguette (AspettoCassa::Schermata::Linguette), come sulle casse dei
// supermercati: a sinistra il riquadro con resto / tipo di pagamento, pezzi e totale e sotto lo
// scontrino che si forma; a destra i tasti divisi in pagine e sotto il tastierino con i tasti di
// sempre (cassetto, shopper, cerca).
//
// Qui c'è solo la disposizione: il campo del lettore, le righe, il tastierino... sono quelli di
// VistaCassa (ospita), e ogni tasto dice solo quale comando è stato toccato (premuto).
class SchermataLinguette : public QWidget {
    Q_OBJECT

public:
    explicit SchermataLinguette(QWidget* parent = nullptr);

    // Pezzi di VistaCassa mostrati qui; chi non è più qui torna nelle colonne con VistaCassa::disponi.
    struct Pezzi {
        QWidget* codice;       // campo del lettore
        QWidget* righe;
        QWidget* scontrini;    // tasti scontrino 1 e 2
        QWidget* messaggio;
        QWidget* avvisoRt;
        QWidget* tastierino;
        QWidget* reparti;      // tasti reparto e rapidi
        QWidget* giornale;
    };
    void ospita(const Pezzi& p);
    void lascia();   // stacca i reparti dalla pagina che scorre, senza cancellarli

    // Caratteri, colori del tema, linguette coi loro tasti e tasto shopper secondo l'aspetto
    void applica(const AspettoCassa& a);

    // Riquadro in alto. "evidenza" colora l'importo (resto da dare)
    void mostraRiquadro(const QString& titolo, Money importo, qint64 pezzi, Money totale, bool evidenza);
    // Scontrino in corso: le righe sono la tabella di VistaCassa, sotto il conto
    void mostraInCorso(const Carrello& c);
    // Scontrino appena emesso, com'è uscito
    void mostraEmesso(const Carrello& c, const QStringList& piede);

    // Chiave di una linguetta di AspettoCassa::pagine
    void apriPagina(const QString& chiave);
    QString pagina() const { return m_pagina; }

    static qint64 pezzi(const Carrello& c);   // gli articoli a peso valgono uno

signals:
    void premuto(const QString& comando);   // chiave di azioniCassa()
    void banconota(int centesimi);          // il cliente ha dato quella banconota
    void articolo(const QString& codice, const QString& scritta);
    void reparto(const TastoPagina& tasto);   // numero o aliquota

private:
    enum class Tinta { Normale, Verde, Blu, Arancio, Rosso };
    struct Tasto {
        QPushButton* pulsante;
        QString icona;
        Tinta tinta;
        int punti;
        QColor sfondo = {};    // tasti delle linguette: pieni di questo colore
        bool iconaScelta = false;   // scelta dall'utente: resta anche col testo molto grande
    };
    QPushButton* tasto(const QString& chiave, const QString& testo, const QString& icona, Tinta tinta, int punti = 12);
    QWidget* aggiungiPagina(const QString& chiave);
    void aggiornaPagine(const QList<PaginaCassa>& pagine);   // linguette dell'utente, ordine, posto, nascoste
    void riempi(const PaginaCassa& pagina);                    // i tasti di una linguetta (non "reparti")
    static QString scrittaDi(const TastoPagina& t, int lettere);   // con il tasto F, se la scritta è quella solita
    struct RigaConto {
        QString nome, valore;
        bool forte = false;
    };
    QList<RigaConto> conto(const Carrello& c) const;   // totale, pagamenti, resto, pezzi

    int m_scala = 100;
    QString m_pagina;
    bool m_toccata = false;              // una linguetta è stata scelta a mano
    QList<PaginaCassa> m_disposte;       // come sono adesso le linguette
    QHash<QString, QWidget*> m_pagine;
    QHash<QString, Linguetta*> m_linguette;
    QList<Tasto> m_tasti;
    QPushButton* m_shopper = nullptr;

    QFrame* m_riquadro = nullptr;
    QLabel* m_titolo = nullptr;
    QLabel* m_importo = nullptr;
    QLabel* m_titoloPezzi = nullptr;
    QLabel* m_titoloTotale = nullptr;
    QLabel* m_pezzi = nullptr;
    QLabel* m_totale = nullptr;
    bool m_evidenza = false;
    QFrame* m_carta = nullptr;           // lo scontrino
    QStackedWidget* m_foglio = nullptr;  // 0 = righe in corso, 1 = scontrino emesso
    QVBoxLayout* m_postoRighe = nullptr;
    QLabel* m_conto = nullptr;
    QTextEdit* m_emesso = nullptr;
    QVBoxLayout* m_sottoScontrino = nullptr;
    QVBoxLayout* m_postoCodice = nullptr;
    QVBoxLayout* m_postoTastierino = nullptr;
    QVBoxLayout* m_postoGiornale = nullptr;
    QHash<QString, QVBoxLayout*> m_postiPagina;
    QHash<QString, QWidget*> m_postiTasti;   // dove stanno i tasti di ogni linguetta
    QScrollArea* m_scorriReparti = nullptr;
    QFrame* m_cornice = nullptr;
    QStackedWidget* m_pila = nullptr;
    QHBoxLayout* m_sopra = nullptr;
    QVBoxLayout* m_lato = nullptr;
};

} // namespace mdr
