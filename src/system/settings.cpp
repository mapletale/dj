#include "settings.h"

#include "log.h"

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

using namespace Qt::StringLiterals;

QJsonObject readJson(const QString &path)
{
    for (const QString &p : {path, path + QStringLiteral(".bak")}) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const auto doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject())
            return doc.object();
    }
    return {};
}

bool writeJson(const QString &path, const QJsonObject &data)
{
    if (QFile current(path); current.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(current.readAll()).isObject()) {
        QFile::remove(path + QStringLiteral(".bak"));
        QFile::copy(path, path + QStringLiteral(".bak"));
    }
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(data).toJson()) > 0 && f.commit();
}

Settings::Settings(const QString &home, QObject *parent) : QObject(parent), m_path(home + QStringLiteral("/settings.json"))
{
    const QJsonObject o = readJson(m_path);
    root = o[u"root"_s].toString();
    volume = qBound(0.0, o[u"volume"_s].toDouble(1), 1.0);
    sounds = o[u"sounds"_s].toBool(true);
    endless = o[u"endless"_s].toBool(false);
    last = o[u"last"_s].toString();
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Settings::save);
}

void Settings::save()
{
    m_timer.stop();
    if (!writeJson(m_path, {{u"root"_s, root}, {u"volume"_s, volume}, {u"sounds"_s, sounds}, {u"endless"_s, endless}, {u"last"_s, last}}))
        logLine(QStringLiteral("settings could not be saved"));
}
