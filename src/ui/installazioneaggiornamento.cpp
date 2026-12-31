#include "installazioneaggiornamento.h"

#include "locale/aggiornatore.h"
#include "locale/ricercaserver.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

#include <iterator>
#include <optional>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace mdr {

namespace {

std::optional<bool> s_pcDelServer;

// Gli argomenti con cui ripartire dopo l'aggiornamento: quelli attuali, senza quelli di aggiorna.ps1 (.sh).
QStringList argomentiDiRiavvio()
{
    QStringList argomenti = QCoreApplication::arguments().mid(1);
    argomenti.removeAll(QStringLiteral("--conferma-avvio"));
    argomenti.removeAll(QStringLiteral("--dopo-aggiornamento"));
    return argomenti;
}

#ifdef Q_OS_WIN
QString inUnaRiga(QStringList argomenti)
{
    for (auto& a : argomenti)
        if (a.contains(QLatin1Char(' ')))
            a = QLatin1Char('"') + a + QLatin1Char('"');
    return argomenti.join(QLatin1Char(' '));
}
#endif

} // namespace

bool avviaInstallazioneAggiornamento(const QString& zip, const QString& versione, const QString& cartellaDati,
                                     QString* errore)
{
    auto fallito = [errore](const QString& testo) {
        if (errore)
            *errore = testo;
        return false;
    };

    const QDir programma(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    const QString nomeScript = QStringLiteral("aggiorna.ps1");
#else
    const QString nomeScript = QStringLiteral("aggiorna.sh");
#endif
    const QString script = programma.filePath(nomeScript);
    if (!QFile::exists(script))
        return fallito(QStringLiteral("Questa copia non è stata installata dal pacchetto: aggiornare a mano."));
    if (!QFile::exists(zip))
        return fallito(QStringLiteral("Pacchetto non trovato: %1").arg(zip));

    // Lo script lavora sulla cartella del programma: si esegue da una copia in TEMP.
    const QString copia = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                              .filePath(QStringLiteral("mdr_") + nomeScript);
    QFile::remove(copia);
    if (!QFile::copy(script, copia))
        return fallito(QStringLiteral("Impossibile preparare lo script di aggiornamento."));

#ifdef Q_OS_WIN
    const QStringList argomenti = {
        QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
        QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
        QStringLiteral("-File"), QDir::toNativeSeparators(copia),
        QStringLiteral("-Zip"), QDir::toNativeSeparators(zip),
        QStringLiteral("-Cartella"), QDir::toNativeSeparators(programma.absolutePath()),
        QStringLiteral("-Dati"), QDir::toNativeSeparators(cartellaDati),
        QStringLiteral("-Versione"), versione,
        QStringLiteral("-IdCassa"), QString::number(QCoreApplication::applicationPid()),
        QStringLiteral("-Programma"), QFileInfo(QCoreApplication::applicationFilePath()).fileName(),
        QStringLiteral("-ArgomentiB64"), QString::fromLatin1((QLatin1Char(' ') + inUnaRiga(argomentiDiRiavvio())).toUtf8().toBase64()),
    };
    // Cartella di lavoro FUORI da quella del programma: Windows non lascia spostare una cartella che
    // è la cartella corrente di un processo, e lo scambio fallirebbe sempre ("è in uso", 0.3.0)
    if (!QProcess::startDetached(QStringLiteral("powershell.exe"), argomenti, QFileInfo(copia).absolutePath()))
        return fallito(QStringLiteral("Impossibile avviare PowerShell."));
#else
    const QStringList argomenti = QStringList{copia, zip, programma.absolutePath(), cartellaDati, versione,
                                              QString::number(QCoreApplication::applicationPid()),
                                              QFileInfo(QCoreApplication::applicationFilePath()).fileName()}
                                + argomentiDiRiavvio();
    if (!QProcess::startDetached(QStringLiteral("/bin/bash"), argomenti, QFileInfo(copia).absolutePath()))
        return fallito(QStringLiteral("Impossibile avviare l'aggiornamento."));
#endif
    return true;
}

bool altroProgrammaAperto(QString* nome)
{
    const bool siamoLaCassa = QCoreApplication::applicationName() == QLatin1String("mdr-cassa");
    const QString altro = siamoLaCassa ? QStringLiteral("mdr-gestione") : QStringLiteral("mdr-cassa");
    if (nome)
        *nome = siamoLaCassa ? QStringLiteral("la gestione") : QStringLiteral("la cassa");
#ifdef Q_OS_WIN
    // Conta solo quello di questa cartella, che l'aggiornamento sostituisce: una cassa di prova
    // aperta da un'altra cartella non c'entra.
    const QString exe = altro + QLatin1String(".exe");
    const QString cercato = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(exe);
    const HANDLE elenco = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (elenco == INVALID_HANDLE_VALUE)
        return false;
    bool aperto = false;
    PROCESSENTRY32W voce{};
    voce.dwSize = sizeof(voce);
    for (BOOL ce = Process32FirstW(elenco, &voce); ce && !aperto; ce = Process32NextW(elenco, &voce)) {
        if (QString::fromWCharArray(voce.szExeFile).compare(exe, Qt::CaseInsensitive) != 0)
            continue;
        aperto = true;   // se non si riesce a leggere il percorso (altro utente) si resta prudenti
        if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, voce.th32ProcessID)) {
            wchar_t percorso[32768];
            DWORD lunghezza = DWORD(std::size(percorso));
            if (QueryFullProcessImageNameW(p, 0, percorso, &lunghezza))
                aperto = QDir::fromNativeSeparators(QString::fromWCharArray(percorso, int(lunghezza)))
                             .compare(cercato, Qt::CaseInsensitive) == 0;
            CloseHandle(p);
        }
    }
    CloseHandle(elenco);
    return aperto;
#else
    const QString cercato = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(altro);
    for (const auto& processo : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (processo.front().isDigit() && QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(processo)) == cercato)
            return true;
    return false;
#endif
}

bool pcDelServer()
{
    if (!s_pcDelServer) {
#ifdef Q_OS_WIN
        QProcess schtasks;
        schtasks.start(QStringLiteral("schtasks"), {QStringLiteral("/Query"), QStringLiteral("/TN"), QStringLiteral("MDR Server")});
        s_pcDelServer = schtasks.waitForFinished(5000) && schtasks.exitStatus() == QProcess::NormalExit && schtasks.exitCode() == 0;
#else
        s_pcDelServer = false;
#endif
    }
    return *s_pcDelServer;
}

void impostaPcDelServer(bool si)
{
    s_pcDelServer = si;
}

bool serverPronto(const QString& versione, const QUrl& server, QString* motivo)
{
    if (server.isEmpty() || pcDelServer())
        return true;
    QString delServer;
    const bool risponde = RicercaServer::leggiVersione(server, &delServer);
    if (risponde && !delServer.isEmpty() && Aggiornatore::confrontaVersioni(delServer, versione) >= 0)
        return true;
    if (motivo)
        *motivo = risponde
            ? QStringLiteral("Prima va aggiornato il server: sul PC del server aprire la gestione e toccare "
                             "«Aggiorna tutto». Poi questo PC si aggiorna da solo alla prossima accensione.")
            : QStringLiteral("Il server adesso non risponde: non si può sapere se è già alla versione %1. "
                             "Si riprova da soli alla prossima accensione.").arg(versione);
    return false;
}

QString esitoAggiornamento(const QString& cartellaDati, bool* riuscito)
{
    QFile f(QDir(cartellaDati).filePath(QStringLiteral("aggiornamenti/esito.txt")));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QString testo = QString::fromUtf8(f.readAll()).trimmed();
    f.close();
    f.remove();
    *riuscito = testo.section(QLatin1Char('|'), 0, 0) == QLatin1String("OK");
    return testo.section(QLatin1Char('|'), 1);
}

bool installaSePronto(const QString& cartellaDati, const QUrl& server)
{
    Aggiornatore controllo(QCoreApplication::applicationVersion(), cartellaDati);
    if (!controllo.cercaPronto() || pcDelServer() || altroProgrammaAperto()
        || !serverPronto(controllo.versionePronta(), server))
        return false;
    return avviaInstallazioneAggiornamento(controllo.zipPronto(), controllo.versionePronta(), cartellaDati);
}

void confermaAvvioRiuscito(const QString& cartellaDati)
{
    QSaveFile f(QDir(cartellaDati).filePath(QStringLiteral("avvio_ok")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QCoreApplication::applicationVersion().toUtf8());
        f.commit();
    }
}

} // namespace mdr
