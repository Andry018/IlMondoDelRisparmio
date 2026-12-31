#pragma once

#include "aspettocassa.h"

#include <QDialog>
#include <QWidget>
#include <functional>
#include <optional>

class QGridLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;

namespace mdr {

class ArchivioLocale;

// Un tasto di una linguetta: prima cosa fa (funzione, articolo, reparto, banconota), poi scritta e colore.
class DialogoTasto : public QDialog {
    Q_OBJECT

public:
    // Senza tasto: se ne fa uno nuovo
    DialogoTasto(ArchivioLocale& archivio, const std::optional<TastoPagina>& tasto, QWidget* parent = nullptr);

    TastoPagina tasto() const;

private:
    void scegli(TastoPagina::Tipo tipo, const QString& valore, const QString& scritta, const QString& colore);
    void cerca(const QString& testo);
    void mostraAnteprima();

    ArchivioLocale& m_archivio;
    TastoPagina m_tasto;
    QStackedWidget* m_passi;
    QStackedWidget* m_scelte;
    QLineEdit* m_cerca;
    QListWidget* m_trovati;
    QLineEdit* m_scritta;
    QPushButton* m_anteprima;
    QLabel* m_cosa;
    QList<QPushButton*> m_colori;
};

// Pagina "Linguette" dell'Aspetto: le linguette della schermata di vendita (nome, colore, posto, ordine,
// nascoste) e quelle fatte dall'utente, coi loro tasti. Ogni modifica vale subito (segnale cambiate).
class EditorLinguette : public QWidget {
    Q_OBJECT

public:
    explicit EditorLinguette(ArchivioLocale& archivio, QWidget* parent = nullptr);

    void mostra(const AspettoCassa& aspetto);
    QList<PaginaCassa> pagine() const { return m_aspetto.pagine; }

    void nuova(const QString& nome);
    void copia();                             // la linguetta scelta, coi suoi tasti
    void scegliPagina(const QString& chiave);
    void metti(int posto, const TastoPagina& tasto);   // posto oltre l'ultimo = in fondo
    QString scelta() const { return m_scelta; }

    std::function<int(QDialog&)> esegui = [](QDialog& d) { return d.exec(); };   // i test ci mettono il loro

signals:
    void cambiate(const QList<PaginaCassa>& pagine);

private:
    PaginaCassa* corrente();
    bool prova(QList<PaginaCassa> pagine);   // false (e spiega) se non si può
    void modifica(const std::function<void(PaginaCassa&)>& f);
    void sposta(int verso);
    void elimina();
    void apriTasto(int posto);
    void spostaTasto(int verso);
    void aggiorna();
    QString chiediNome(const QString& titolo, const QString& attuale);

    ArchivioLocale& m_archivio;
    AspettoCassa m_aspetto;
    QString m_scelta;
    int m_tasto = -1;
    QListWidget* m_elenco;
    QPushButton* m_nome;
    QPushButton* m_alto;
    QPushButton* m_lato;
    QPushButton* m_visibile;
    QPushButton* m_elimina;
    QList<QPushButton*> m_colori;
    QList<QPushButton*> m_perRiga;
    QWidget* m_rigaPerRiga;
    QWidget* m_tasti;
    QGridLayout* m_griglia;
    QWidget* m_barraTasti;
    QList<QPushButton*> m_azioniTasto;
    QLabel* m_messaggio;
};

} // namespace mdr
