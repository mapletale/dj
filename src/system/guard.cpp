#include "guard.h"

#include "log.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QProcess>
#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <string>
#include <thread>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {

QString crashMark(const QString &home) { return home + QStringLiteral("/crashed"); }

// The handlers only create an empty file: that is allowed even in a dying process.
#ifdef Q_OS_WIN
wchar_t markPath[4096];
LONG WINAPI onCrash(EXCEPTION_POINTERS *)
{
    const HANDLE h = CreateFileW(markPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
    return EXCEPTION_CONTINUE_SEARCH;
}
void onAbort(int) { onCrash(nullptr); }
void installHandlers(const QString &path)
{
    const auto n = path.left(4095).toWCharArray(markPath);
    markPath[n] = 0;
    SetUnhandledExceptionFilter(onCrash);
    std::signal(SIGABRT, onAbort);
}
#else
char markPath[4096];
void onCrash(int sig)
{
    const int fd = ::open(markPath, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (fd >= 0)
        ::close(fd);
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
void installHandlers(const QString &path)
{
    qstrncpy(markPath, QFile::encodeName(path).constData(), sizeof markPath);
    // A separate stack, so that even a stack overflow is noticed.
    static char stack[64 * 1024];
    stack_t alt{};
    alt.ss_sp = stack;
    alt.ss_size = sizeof stack;
    sigaltstack(&alt, nullptr);
    struct sigaction action{};
    action.sa_handler = onCrash;
    action.sa_flags = SA_ONSTACK;
    for (const int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL})
        sigaction(sig, &action, nullptr);
}
#endif

void killProcess(qint64 pid)
{
#ifdef Q_OS_WIN
    if (const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, DWORD(pid))) {
        TerminateProcess(h, 1);
        CloseHandle(h);
    }
#else
    ::kill(pid_t(pid), SIGKILL);
#endif
}

} // namespace

// Arguments: home, program, process id of the jukebox, crashes so far.
int runGuard(const QStringList &args)
{
    if (args.size() < 4)
        return 2;
#ifndef Q_OS_WIN
    ::setsid(); // Ctrl+C in a terminal is meant for the jukebox
#endif
    const QString home = args[0], program = args[1];
    const qint64 pid = args[2].toLongLong();
    const int crashes = args[3].toInt();
    openLog(home);

    std::atomic<int> silent{0};
    std::atomic<bool> closed{false}, goodbye{false};
    std::thread([&] {
        std::string line;
        while (std::getline(std::cin, line)) {
            silent = 0;
            if (line.starts_with("bye"))
                goodbye = true;
        }
        closed = true;
    }).detach();

    // Counted in steps, not by the clock: a laptop that slept all night is not a frozen one.
    int steps = 0;
    bool frozen = false;
    while (!closed) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        ++steps;
        if (!frozen && ++silent > 5 * 30) {
            logLine(QStringLiteral("no sign of life for 30 s, restarting"));
            frozen = true;
            killProcess(pid);
        }
        if (frozen && silent > 5 * 40)
            break;
    }
    const bool crashed = QFile::exists(crashMark(home));
    if (goodbye || (!crashed && !frozen))
        return 0;
    QFile::remove(crashMark(home));
    // An hour of good work forgives the past.
    const int count = (steps > 5 * 3600 ? 0 : crashes) + 1;
    logLine(QStringLiteral("the jukebox went down, crash number %1").arg(count));
    if (count > 5)
        return 1;
    std::this_thread::sleep_for(std::chrono::milliseconds(300 * count));
    QProcess::startDetached(program, {QStringLiteral("--after-crash=%1").arg(count)});
    return 0;
}

Guard::Guard(const QString &home, int crashesSoFar, QObject *parent) : QObject(parent), m_process(new QProcess(this))
{
    QFile::remove(crashMark(home));
    installHandlers(crashMark(home));
    const QString self = QCoreApplication::applicationFilePath();
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    m_process->setStandardOutputFile(QProcess::nullDevice());
    m_process->setStandardErrorFile(QProcess::nullDevice());
    m_process->start(self, {QStringLiteral("--guard"), home, appImage.isEmpty() ? self : appImage,
                            QString::number(QCoreApplication::applicationPid()), QString::number(crashesSoFar)});
    connect(&m_beat, &QTimer::timeout, this, [this] { m_process->write("beat\n"); });
    m_beat.start(2000);
}

Guard::~Guard()
{
    m_beat.stop();
    m_process->write("bye\n");
    m_process->closeWriteChannel();
    if (!m_process->waitForFinished(1500))
        m_process->kill();
}
