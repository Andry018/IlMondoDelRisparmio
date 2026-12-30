#pragma once

#include "vistaserver.h"

#include <QMap>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace mdr {

class TabellaServer;

// Anagrafica fornitori (servono a carichi e fatture passive: il fornitore si riconosce dalla partita IVA).
class VistaFornitori : public VistaServer {
    Q_OBJECT

public:
    explicit VistaFornitori(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;
    void trova(const QString& testo, const QString& campo, const QString& valore);   // cerca e sceglie quella riga (poi aggiorna)
    void modifica(const QJsonObject& fornitore);   // vuoto = nuovo

private:
    QLineEdit* m_cerca = nullptr;
    TabellaServer* m_tabella = nullptr;
};

// Operatori (solo amministratore): nome, ruolo, codice per la cassa, PIN, attivo.
// Gli account di accesso si creano sul server (Supabase Studio): qui si gestisce il resto.
class VistaOperatori : public VistaServer {
    Q_OBJECT

public:
    explicit VistaOperatori(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;

signals:
    void utentiGestione(const QStringList& nomi);   // chi può entrare in gestione: i nomi da toccare all'accesso

private:
    void modifica(const QJsonObject& operatore);
    void impostaPin();
    void nuovoUtente();
    void eliminaUtente();
    // Le casse si collegano dal loro PC (CollegamentoCassa): qui si vedono e si eliminano
    void eliminaCassa();
    // La riga scelta, o un avviso di sceglierla
    std::optional<QJsonObject> scelta(TabellaServer* tabella, const QString& titolo, const QString& cosa);
    void chiama(const QString& funzione, const QJsonObject& parametri, const QString& titolo);   // poi aggiorna

    TabellaServer* m_tabella = nullptr;
    TabellaServer* m_casse = nullptr;
};

// Dati del negozio (tabella impostazioni): servono alle fatture elettroniche.
class VistaNegozio : public VistaServer {
    Q_OBJECT

public:
    explicit VistaNegozio(ClientServer& client, QWidget* parent = nullptr);
    void aggiorna() override;

private:
    void salva();

    QMap<QString, QLineEdit*> m_campi;
    QCheckBox* m_bollo = nullptr;
    QLabel* m_stato = nullptr;
    QPushButton* m_salva = nullptr;
};

} // namespace mdr
