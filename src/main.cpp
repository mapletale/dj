#include "app.h"
#include "system/guard.h"
#include "system/log.h"
#include "ui/canvas.h"
#include "ui/machine.h"
#include "ui/window.h"
#include "ui/words.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLocale>
#include <QLockFile>
#include <QStandardPaths>
#include <clocale>
#include <csignal>

#ifndef Q_OS_WIN
#include <QSocketNotifier>
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace {

#ifndef Q_OS_WIN
int quitPipe[2];
void onQuitSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const auto n = ::write(quitPipe[1], &c, 1);
}
#endif

// A polite request from the system to end is a normal way to close the jukebox.
void quitOnSignals(QObject *parent)
{
#ifndef Q_OS_WIN
    if (::pipe(quitPipe) != 0)
        return;
    auto *n = new QSocketNotifier(quitPipe[0], QSocketNotifier::Read, parent);
    QObject::connect(n, &QSocketNotifier::activated, qApp, &QCoreApplication::quit);
    for (const int s : {SIGTERM, SIGINT, SIGHUP})
        std::signal(s, onQuitSignal);
#else
    Q_UNUSED(parent);
#endif
}

} // namespace

int main(int argc, char **argv)
{
    if (const auto code = runHelperRole(argc, argv))
        return *code;

    setIdentity();
    QApplication::setDesktopFileName(u"dornix-jukebox"_s);
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C"); // libmpv insists
    QApplication::setQuitOnLastWindowClosed(false);
    quitOnSignals(&app);

    const QString home = homeFolder();
    const QString doorbell = u"dornix-jukebox-"_s + QString::number(qHash(home), 16);
    QLockFile lock(home + u"/lock"_s);
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1500)) { // already running: ring the bell and leave
        QLocalSocket socket;
        socket.connectToServer(doorbell);
        socket.waitForConnected(1000);
        return 0;
    }
    openLog(home);
    logLine(u"start %1, Qt %2"_s.arg(QCoreApplication::applicationVersion(), QLatin1String(qVersion())));

    int crashes = 0;
    bool guarded = true;
    for (const QString &a : app.arguments()) {
        if (a.startsWith(u"--after-crash="))
            crashes = a.section(u'=', 1).toInt();
        else if (a == u"--no-guard") // for the debugger, which wants to see the crash itself
            guarded = false;
    }
    std::unique_ptr<Guard> guard;
    if (guarded)
        guard = std::make_unique<Guard>(home, crashes);

    // If the last start died before the first picture appeared, the graphics driver is the
    // usual suspect. Start without it this time.
    const QString starting = home + u"/starting"_s;
    const bool safe = QFile::exists(starting);
    if (safe)
        logLine(u"the last start failed, painting without the graphics card"_s);
    if (QFile f(starting); f.open(QIODevice::WriteOnly))
        f.close();

    if (!loadFonts())
        logLine(u"some fonts are missing"_s);
    chooseLanguage(QLocale::system().uiLanguages().value(0, QLocale::system().name()));

    int code = 0;
    {
        Screen screen(safe);
        Machine machine(home, screen.window());
        screen.attach(&machine);
        QObject::connect(&screen, &Screen::firstFrame, &app, [starting] { QFile::remove(starting); });
        QObject::connect(&screen, &Screen::closed, &app, &QCoreApplication::quit);
        QObject::connect(&machine, &Machine::quitRequested, &app, &QCoreApplication::quit);

        QFileDialog dialog;
        dialog.setFileMode(QFileDialog::Directory);
        dialog.setOption(QFileDialog::ShowDirsOnly);
        dialog.setWindowTitle(words().pick);
        QObject::connect(&machine, &Machine::folderDialogRequested, &app, [&](const QString &at) {
            const QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
            dialog.setDirectory(!at.isEmpty() && QDir(at).exists() ? at : music);
            dialog.winId();
            dialog.windowHandle()->setTransientParent(screen.window());
            dialog.open();
        });
        QObject::connect(&dialog, &QFileDialog::fileSelected, &machine, [&](const QString &path) { machine.chooseFolder(QDir(path).absolutePath()); });

        QLocalServer bell;
        QLocalServer::removeServer(doorbell);
        bell.listen(doorbell);
        QObject::connect(&bell, &QLocalServer::newConnection, &app, [&] {
            bell.nextPendingConnection()->deleteLater();
            screen.window()->raise();
            screen.window()->requestActivate();
        });

        // Two crashes within a short time: do not put on the same record again.
        machine.begin(crashes == 1);
        screen.show();
        code = app.exec();
        screen.window()->hide();
    }
    QFile::remove(starting);
    QFile::remove(home + u"/session.json"_s);
    logLine(u"end"_s);
    return code;
}
