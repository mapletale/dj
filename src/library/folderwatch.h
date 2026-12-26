#pragma once
#include <QString>
#include <functional>
#include <memory>

// Tells when something changes among the music, so that a new record appears at once and a
// sleeping drive is not woken up only to find out that nothing is new.
class FolderWatch
{
public:
    // `changed` is called from another thread.
    FolderWatch(const QString &root, std::function<void()> changed);
    ~FolderWatch();

    // Called for every folder that is about to be read. Only Linux needs it, the others watch
    // everything below the root by themselves.
    void add(const QByteArray &folder);
    // False if the system cannot tell about every change: a network drive, or too many folders.
    bool reliable() const;

private:
    struct Private;
    std::unique_ptr<Private> d;
};
