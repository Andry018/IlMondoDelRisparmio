#pragma once

#include "locale/operazionicassa.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QTextEdit;

namespace mdr {

// Fondo cassa e prelievo: importo col tastierino o con le banconote, motivo facoltativo.
class DialogoMovimento : public QDialog {
    Q_OBJECT

public:
    DialogoMovimento(const QString& tipo, Money nelCassetto, QWidget* parent = nullptr);
    Money importo() const;
    QString motivo() const;

private:
    void aggiorna();

    bool m_prelievo;
    Money m_nelCassetto;
    QLineEdit* m_cifre = nullptr;   // centesimi, come sul tastierino della cassa
    QLineEdit* m_motivo = nullptr;
    QLabel* m_importo = nullptr;
    QLabel* m_avviso = nullptr;
    QPushButton* m_ok = nullptr;
};

// Rapporto di cassa (lettura senza chiusura): incassi, fondo, prelievi e contanti che devono
// esserci nel cassetto. Si può contare il cassetto e vedere la differenza, e stampare tutto su
// un documento non fiscale. Anche del turno prima dell'ultima chiusura Z.
class DialogoRapporto : public QDialog {
    Q_OBJECT

public:
    DialogoRapporto(OperazioniCassa& op, const ArchivioLocale& archivio, QWidget* parent = nullptr);

private:
    void aggiorna();
    std::optional<Money> contati() const;

    OperazioniCassa& m_op;
    const ArchivioLocale& m_archivio;
    bool m_precedente = false;
    QTextEdit* m_testo = nullptr;
    QLineEdit* m_contati = nullptr;
    QLabel* m_differenza = nullptr;
    QLabel* m_esito = nullptr;
    QPushButton* m_turno = nullptr;
};

// Righe del rapporto per la stampante del registratore (32 caratteri).
QStringList righeRapporto(const RiepilogoAzzeramento& r, const QString& terminale, const QDateTime& quando,
                          std::optional<Money> contati = {});

// Codice lotteria del cliente, letto col lettore o scritto con la tastiera a schermo.
class DialogoLotteria : public QDialog {
    Q_OBJECT

public:
    explicit DialogoLotteria(const QString& attuale, QWidget* parent = nullptr);
    QString codice() const;   // vuoto: scontrino senza lotteria

protected:
    void accept() override;   // resta aperta se il codice non va bene

private:
    QLineEdit* m_codice = nullptr;
    QLabel* m_errore = nullptr;
};

} // namespace mdr
