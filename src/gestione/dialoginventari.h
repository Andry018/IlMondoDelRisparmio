#pragma once

#include <QDialog>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace mdr {

class ClientServer;
class TabellaServer;

// Inventario completo (o di alcuni reparti) dalla gestione, come dal palmare: si apre un
// inventario, si registrano le conte (anche da più palmari insieme), si controllano le
// differenze e si chiude registrando le rettifiche, con la scelta di azzerare gli articoli non
// contati. RPC apri_inventario, registra_conta, chiudi_inventario, annulla_inventario; viste
// v_inventari e v_inventario_righe (docs/API.md, "Palmare").
//
// Senza inventario aperto resta la rettifica di un solo articolo (rettifica_inventario).
class DialogoInventari : public QDialog {
    Q_OBJECT

public:
    DialogoInventari(ClientServer& client, QWidget* parent = nullptr);

    void aggiorna();   // elenco inventari e righe di quello scelto

signals:
    void rettificaArticolo();   // "Rettifica un articolo…": la conta di un solo articolo, subito

private:
    void mostraInventario();          // stato, pulsanti e righe dell'inventario scelto
    void caricaRighe();
    void nuovoInventario();
    void chiudiInventario();
    void annullaInventario();
    void leggiCodice();                             // la pistola (o la tastiera) ha dato un codice
    void mostraArticolo(const QJsonObject& articolo);
    void leggiGiaContato();
    void registraConta(bool inTutto = false);       // inTutto: annulla le conte di prima dell'articolo
    void contaUno(const QString& codice);           // "Ogni lettura conta 1 pezzo"
    void invia(const QJsonObject& articolo, qint64 millesimi, const QString& idConta,
               std::function<void(const QString& errore)> fatto);
    void annullaConte(QStringList ids, std::function<void(const QString& errore)> fatto);
    void togliUltima();
    void messaggio(const QString& testo, bool errore = false);
    void pulisciConta();
    bool lettaDallaPistola(const QString& testo) const;
    QStringList daSistemare() const;
    void salvaDaSistemare(const QStringList& codici);
    void mostraDaSistemare();
    QJsonObject inventarioScelto() const;
    bool aperto() const;

    ClientServer& m_client;
    QJsonArray m_inventari;
    QComboBox* m_scelta;
    QLabel* m_stato;
    QPushButton* m_nuovo;
    QPushButton* m_chiudi;
    QPushButton* m_annulla;
    QLineEdit* m_codice;
    QLabel* m_articolo;
    QLineEdit* m_quantita;
    QLabel* m_unita;
    QLabel* m_gia;
    QCheckBox* m_uno;
    QPushButton* m_registra;
    QPushButton* m_inTutto;
    QPushButton* m_togli;
    QLabel* m_esito;
    QWidget* m_riquadroSistemare;
    QLabel* m_sistemare;
    QCheckBox* m_soloDifferenze;
    TabellaServer* m_righe;
    QLabel* m_totali;
    QTimer* m_fraPoco;              // un solo aggiornamento della tabella per tante letture di fila
    QJsonObject m_letto;            // l'articolo di cui si aspetta la quantità
    QStringList m_conteDiPrima;     // le sue conte ancora valide
    QString m_idConta;              // resta lo stesso se si riprova: il server non la conta due volte
    QString m_ultimaConta, m_ultimaDescrizione;
    bool m_correggeTutti = false;   // responsabile o amministratore: può togliere anche le conte degli altri
    bool m_inCorso = false;
    int m_ricerca = 0;
    // Una pistola "scrive" molto più in fretta di una persona
    QElapsedTimer m_ultimoTasto, m_inizioRaffica;
    QString m_quantitaScritta, m_quantitaPrima;
    int m_raffica = 0;
};

} // namespace mdr
