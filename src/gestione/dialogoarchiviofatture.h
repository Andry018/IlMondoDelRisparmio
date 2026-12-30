#pragma once

#include "locale/clientserver.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace mdr {

class TabellaServer;

// Fattura elettronica in una finestra da leggere e stampare. azione: tasto in più ("Importa");
// restituisce true se si è premuto quello.
bool mostraFattura(QWidget* parent, const QString& titolo, const QString& xml, const QString& azione = {});

// "Archivio fatture storiche" (scheda Fatture): le fatture elettroniche di prima del gestionale,
// caricate dai file di Aruba o di SystemApp. Solo da consultare: cerca, vedi, stampa, salva XML.
class DialogoArchivioFatture : public QDialog {
    Q_OBJECT

public:
    // anno: già scelto e senza "Carica fatture…" (si sta consultando un anno passato)
    DialogoArchivioFatture(ClientServer& client, QWidget* parent = nullptr, int anno = 0);

    void trova(const QString& testo, const QString& id);   // cerca e sceglie quella fattura

    // Carica i file di una cartella (anche sottocartelle). "fatto" riceve il riepilogo da mostrare.
    void importaCartella(const QString& cartella, const QString& fonte, std::function<void(const QString&)> fatto);

private:
    void aggiorna();
    void scegliCartella();
    void mostra();
    void salvaXml();

    ClientServer& m_client;
    TabellaServer* m_tabella;
    QLineEdit* m_cerca;
    QComboBox* m_direzione;
    QComboBox* m_anno;
    QPushButton* m_vedi;
    QPushButton* m_salva;
    QLabel* m_avanzamento;
};

} // namespace mdr
