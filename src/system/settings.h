#pragma once
#include <QJsonObject>
#include <QObject>
#include <QTimer>

// A power cut at any moment leaves either the old file or the new one, never half of it.
QJsonObject readJson(const QString &path);
bool writeJson(const QString &path, const QJsonObject &data);

class Settings : public QObject
{
    Q_OBJECT
public:
    explicit Settings(const QString &home, QObject *parent = nullptr);

    QString root;         // the music folder
    double volume = 1;    // 0..1
    bool sounds = true;   // noises of the mechanism
    bool endless = false; // put on the next record by itself
    QString last;         // id of the record that was on last

    void saveSoon() { m_timer.start(500); }
    void save();

private:
    QString m_path;
    QTimer m_timer;
};
