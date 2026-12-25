#pragma once
#include "album.h"

#include <QElapsedTimer>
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
    void rescan(); // right now, with another chance for files that could not be read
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
    void changed();
    void scanned(size_t list, bool empty, bool watched, bool retry);
    void watch();

    QString m_home, m_root;
    Worker m_catalogue, m_covers;
    QHash<QString, std::pair<std::function<void(QString)>, int>> m_waiting;
    // Waiting is counted in steps of m_watch, not by the clock: a laptop that slept all night has
    // not waited for a file all night.
    QString m_probing, m_failed;
    int m_probingSteps = 0;
    QSet<QString> m_bad; // stopped the librarian during this pass
    QTimer m_rescan, m_changed, m_watch;
    bool m_scanning = false, m_again = false; // again: something changed while the folder was being read
    bool m_anew = false, m_anewNext = false;  // unreadable files get another chance
    bool m_byChange = false;                  // why the present scan was started
    bool m_retried = false;                   // the second chance comes soon, the third one later
    int m_calm = 0;                           // the least pause between changes and a look at them
    size_t m_lastList = 0;
    QElapsedTimer m_sinceChange;
    int m_generation = 0;
    bool m_closing = false;
    QThreadPool m_unpacker;
};
