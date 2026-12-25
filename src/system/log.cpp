#include "log.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <cstdio>
#include <mutex>

namespace {
QString logPath;
std::mutex logMutex;
} // namespace

void openLog(const QString &home) { logPath = home + QStringLiteral("/jukebox.log"); }

void logLine(const QString &text)
{
    const QByteArray line = (QDateTime::currentDateTime().toString(Qt::ISODateWithMs) + u' ' + text + u'\n').toUtf8();
    const std::lock_guard lock(logMutex);
    if (qEnvironmentVariableIsSet("JUKEBOX_VERBOSE"))
        std::fputs(line.constData(), stderr);
    if (logPath.isEmpty())
        return;
    if (QFileInfo(logPath).size() > 1'000'000) {
        const QString old = QString(logPath).replace(QStringLiteral(".log"), QStringLiteral(".old.log"));
        QFile::remove(old);
        QFile::rename(logPath, old);
    }
    if (QFile f(logPath); f.open(QIODevice::Append))
        f.write(line);
}
