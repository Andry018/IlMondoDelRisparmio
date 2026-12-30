#pragma once

#include "finestrabase.h"
#include "aspettocassa.h"
#include "locale/operazionicassa.h"

#include <QDialog>
#include <QPointer>
#include <QUuid>

#include <functional>

class QLabel;

namespace mdr {

class PersonalizzaCassa;
class SchermoCliente;
class VistaAspetto;
class VistaCassa;
class VistaVendite;

// Finestra di mdr-cassa: vendita, giornale vendite della cassa e impostazioni della postazione.
class FinestraCassa : public FinestraBase {
    Q_OBJECT

public:
    using FinestraBase::vistaImpostazioni;
    FinestraCassa(ArchivioLocale& archivio, OperazioniCassa& operazioni, Impostazioni impostazioni,
                  QString fileImpostazioni, QString infoPostazione, QWidget* parent = nullptr);

    VistaCassa* cassa() const { return m_cassa; }
    VistaVendite* vendite() const { return m_vendite; }
    VistaAspetto* aspetto() const { return m_aspetto; }
    SchermoCliente* schermoCliente() const { return m_schermoCliente; }
    // Modalità "Personalizza la schermata": finestra sopra la cassa, anteprima dal vivo.
    void personalizza();
    // Fattura di uno scontrino emesso (finestra col cliente); senza id: l'ultimo di oggi
    void fattura(const QUuid& vendita = {});
    std::function<int(QDialog&)> eseguiFattura = [](QDialog& d) { return d.exec(); };   // sostituibile nei test
    PersonalizzaCassa* finestraPersonalizza() const;

protected:
    void closeEvent(QCloseEvent* e) override;
    void impostazioniApplicate(const Impostazioni& imp) override;
    void sincronizzazioneTerminata(bool ok, int inviate, int articoli) override;
    void schedaAttivata(QWidget* scheda) override;
    void aggiornaStato() override;
    bool puoInstallareAggiornamento(QString* motivo) override;

private:
    ArchivioLocale& m_archivioCassa;
    OperazioniCassa& m_op;

    VistaCassa* m_cassa = nullptr;
    VistaVendite* m_vendite = nullptr;
    VistaAspetto* m_aspetto = nullptr;
    SchermoCliente* m_schermoCliente = nullptr;
    QPointer<PersonalizzaCassa> m_personalizza;
    void applicaAspetto(const AspettoCassa& a);
    QString m_fileImpostazioni;   // anche l'aspetto della cassa sta lì ([aspetto])

    QLabel* m_statoTerminale = nullptr;
    QLabel* m_statoCoda = nullptr;
    QLabel* m_statoOperatore = nullptr;
    QLabel* m_avviso = nullptr;   // orologio sbagliato, account di un altro terminale
    QLabel* m_addestramento = nullptr;   // registratore in addestramento o simulatore: documenti non fiscali
    void aggiornaAvvisoRt();
    QString m_terminale;
    void controllaServer();
};

} // namespace mdr
