#include "app.h"

#include "library/librarian.h"
#include "system/guard.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <cstring>

using namespace Qt::StringLiterals;

void setIdentity()
{
    QCoreApplication::setApplicationName(u"Dornix Jukebox Qt"_s); // a folder of its own, apart from the Electron version
    QCoreApplication::setApplicationVersion(QStringLiteral(JUKEBOX_VERSION));
}

QString homeFolder()
{
    QString home = qEnvironmentVariable("JUKEBOX_HOME");
    if (home.isEmpty())
        home = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(home);
    return QDir(home).absolutePath();
}

std::optional<int> runHelperRole(int argc, char **argv)
{
    if (argc < 2)
        return std::nullopt;
    const bool librarian = !std::strcmp(argv[1], "--librarian"), guard = !std::strcmp(argv[1], "--guard");
    if (!librarian && !guard)
        return std::nullopt;
    setIdentity();
    QCoreApplication app(argc, argv); // no window, and no icon in the Dock
    return librarian ? runLibrarian() : runGuard(app.arguments().mid(2));
}
