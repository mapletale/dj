#pragma once
#include <QObject>
#include <QString>
#include <QTimer>

class QProcess;

// If the jukebox crashes or freezes, a tiny companion process puts it back on screen, and the
// record goes on from the same place. Started with "--guard" from this same program.
// Closing the program on purpose, or killing it, does not bring it back.

int runGuard(const QStringList &args);

class Guard : public QObject
{
    Q_OBJECT
public:
    Guard(const QString &home, int crashesSoFar, QObject *parent = nullptr);
    ~Guard() override;

private:
    QProcess *m_process;
    QTimer m_beat;
};
