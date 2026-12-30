#include "dimostrativi.h"
#include "finestragestione.h"
#include "impostazioni.h"
#include "installazioneaggiornamento.h"
#include "italiano.h"
#include "locale/archiviolocale.h"
#include "primainstallazione.h"
#include "serverlocale.h"
#include "stile.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

// La finestra della gestione già aperta (titolo di FinestraGestione) torna in primo piano.
bool portaDavanti()
{
#ifdef Q_OS_WIN
    const HWND finestra = FindWindowW(nullptr, L"Mondo del Risparmio \u2014 Gestione");
    if (!finestra || !IsWindowVisible(finestra))
        return false;
    if (IsIconic(finestra))
        ShowWindow(finestra, SW_RESTORE);
    SetForegroundWindow(finestra);
    return true;
#else
    return false;
#endif
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("mdr-gestione"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icona.png")));   // logo blu (risorse/icona.svg)
    QApplication::setOrganizationName(QStringLiteral("Mondo del Risparmio"));
    QApplication::setApplicationVersion(QStringLiteral(MDR_VERSIONE));
    QApplication::setStyle(QStringLiteral("Fusion"));
    mdr::usaItaliano(app);   // pulsanti standard (Annulla, Sì/No...) e date in italiano
    mdr::applicaStile(mdr::TemaStile::Chiaro);   // aspetto comune (src/ui/stile)

    QCommandLineParser opzioni;
    opzioni.setApplicationDescription(QStringLiteral("Gestionale di Mondo del Risparmio"));
    opzioni.addHelpOption();
    QCommandLineOption cartella(QStringLiteral("dati"),
                                QStringLiteral("Cartella di archivio locale e impostazioni."), QStringLiteral("cartella"));
    QCommandLineOption finestra(QStringLiteral("finestra"),
                                QStringLiteral("Finestra di dimensione fissa, es. 1024x768 (prove)."), QStringLiteral("LxA"));
    QCommandLineOption confermaAvvio(QStringLiteral("conferma-avvio"),
                                     QStringLiteral("Usata da aggiorna.ps1: conferma che la nuova versione parte."));
    QCommandLineOption dopoAggiornamento(QStringLiteral("dopo-aggiornamento"),
                                         QStringLiteral("Usata da aggiorna.ps1: aggiornamento non riuscito, non riprovare subito."));
    QCommandLineOption primaInstallazione(QStringLiteral("prima-installazione"),
                                          QStringLiteral("Rifà la prima installazione guidata (server del negozio)."));
    opzioni.addVersionOption();
    opzioni.addOptions({cartella, finestra, confermaAvvio, dopoAggiornamento, primaInstallazione});
    opzioni.process(app);

    // Cartella e file propri, separati da quelli di mdr-cassa: i due programmi possono girare
    // insieme sullo stesso PC senza contendersi l'archivio.
    QDir dati(opzioni.isSet(cartella)
                  ? opzioni.value(cartella)
                  : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    // Cassa e gestione avviate insieme la prima volta creano la stessa cartella madre: mkpath può
    // fallire per la corsa, e l'archivio non si aprirebbe. Si riprova.
    for (int tentativo = 0; tentativo < 5 && !dati.mkpath(QStringLiteral(".")); ++tentativo)
        QThread::msleep(100);
    const QString fileArchivio = dati.absoluteFilePath(QStringLiteral("gestione.sqlite"));
    const QString fileImpostazioni = dati.absoluteFilePath(QStringLiteral("mdr-gestione.ini"));
    mdr::applicaStile(mdr::caricaTema(fileImpostazioni));   // quello scelto nelle Impostazioni

    // Aggiornamento già scaricato e verificato: si installa adesso (vedi mdr-cassa).
    // Non se il server del negozio è ancora alla versione vecchia (vedi serverPronto).
    if (!opzioni.isSet(confermaAvvio) && !opzioni.isSet(dopoAggiornamento)
        && mdr::installaSePronto(dati.absolutePath(), QUrl(mdr::Impostazioni::carica(fileImpostazioni).server)))
        return 0;

    // Una sola gestione: sul PC del server parte da sola all'accensione, e chi tocca l'icona intanto
    // deve ritrovare quella, non aprirne un'altra sullo stesso archivio.
    QLockFile unaSola(dati.absoluteFilePath(QStringLiteral("mdr-gestione.lock")));
    unaSola.setStaleLockTime(0);   // vale finché il programma che l'ha preso è vivo
    if (!unaSola.tryLock(300)) {
        if (!opzioni.isSet(confermaAvvio) && !opzioni.isSet(cartella) && portaDavanti())
            return 0;
        if (!unaSola.tryLock(5000)) {   // dopo un aggiornamento quella di prima può essere in chiusura
            if (opzioni.isSet(confermaAvvio))
                return 1;
            QMessageBox::information(nullptr, QStringLiteral("Gestione già aperta"),
                                     QStringLiteral("La gestione è già aperta su questo PC: usare quella finestra."));
            return 0;
        }
    }

    // Primo avvio o richiesta: procedura guidata (vedi mdr-cassa)
    const bool primoAvvio = !QFileInfo::exists(fileImpostazioni);
    auto impostazioni = mdr::Impostazioni::carica(fileImpostazioni);
    // Senza un server non c'è un accesso da fare: si chiede di trovarlo, non si apre il menu
    if ((primoAvvio || impostazioni.server.isEmpty() || opzioni.isSet(primaInstallazione)) && !opzioni.isSet(confermaAvvio)) {
        mdr::PrimaInstallazione guida(mdr::Postazione::Gestione, impostazioni);
        if (guida.exec() == QDialog::Accepted) {
            impostazioni = guida.impostazioni();
            impostazioni.salva(fileImpostazioni);
        }
    }

    mdr::ArchivioLocale archivio(fileArchivio);
    if (!archivio.apri()) {
        QMessageBox::critical(nullptr, QStringLiteral("Archivio locale"),
                              QStringLiteral("Impossibile aprire %1:\n%2").arg(fileArchivio, archivio.ultimoErrore()));
        return 1;
    }
    if (archivio.contaArticoli() == 0 && impostazioni.server.isEmpty()) {
        for (const auto& a : mdr::articoliDimostrativi())
            archivio.salvaArticolo(a);
    }

    const QString info = QStringLiteral("Archivio: %1<br>Impostazioni: %2")
                             .arg(QDir::toNativeSeparators(fileArchivio), QDir::toNativeSeparators(fileImpostazioni));

    mdr::FinestraGestione principale(archivio, impostazioni, fileImpostazioni, info);
    const auto dimensione = opzioni.value(finestra).split(QLatin1Char('x'));
    if (dimensione.size() == 2 && dimensione[0].toInt() > 0 && dimensione[1].toInt() > 0) {
        principale.resize(dimensione[0].toInt(), dimensione[1].toInt());
        principale.show();
    } else {
        principale.showMaximized();
    }
    // Sul PC del server: si avvia il server del negozio (database e servizi) se non è già acceso,
    // e si aspetta che risponda. Sugli altri PC l'attività non esiste e non succede nulla.
    mdr::avviaServerLocale(&principale, [&principale](bool avviato) {
        if (avviato)
            principale.attendiServer();
        else
            principale.serverLocaleAssente();
    });
    if (opzioni.isSet(confermaAvvio)) {
        QTimer::singleShot(3000, &principale, [cartellaDati = dati.absolutePath()] {
            mdr::confermaAvvioRiuscito(cartellaDati);
        });
    }
    return app.exec();
}
