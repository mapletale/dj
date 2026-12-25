#pragma once
#include "album.h"

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <functional>

// The jukebox side of the librarian. Two processes: one catalogues, the other prepares covers,
// so that sleeves appear at once even while a huge library is being read for the first time.
class LibrarianClient : public QObject
{
    Q_OBJECT
public:
    explicit LibrarianClient(const QString &home, QObject *parent = nullptr);
    ~LibrarianClient() override;

    void setRoot(const QString &root);
    void scanSoon(int ms) { m_rescan.start(ms); }
    // Calls back with the path of a ready picture, or an empty string if the record has none.
    void requestCover(const Album &album, std::function<void(QString)> done);

signals:
    void albumsReady(const QList<Album> &albums, bool finished, int filesLeft);
    void unreachable();

private:
    struct Worker {
        QProcess *process = nullptr;
        QByteArray buffer;
        int crashes = 0; // in a row, without a file to blame
    };
    void start(Worker &w);
    void receive(Worker &w, const QByteArray &body);
    void ended(Worker &w);
    void scan();
    void watch();

    QString m_home, m_root;
    Worker m_catalogue, m_covers;
    QHash<QString, std::pair<std::function<void(QString)>, qint64>> m_waiting;
    QString m_probing;
    qint64 m_probingSince = 0;
    QSet<QString> m_bad;
    QTimer m_rescan, m_watch;
    int m_generation = 0;
    bool m_closing = false;
    QThreadPool m_unpacker;
};
