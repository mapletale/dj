#include "folderwatch.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <atomic>
#include <thread>

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreServices/CoreServices.h>
#else
#include <cerrno>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>
#endif

namespace {

// Changes made by other computers on a shared drive are not reported.
bool isRemote(const QString &root)
{
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(root);
    if (native.startsWith(QStringLiteral("\\\\")))
        return true;
    return GetDriveTypeW(reinterpret_cast<const wchar_t *>((native.left(2) + u'\\').utf16())) == DRIVE_REMOTE;
#else
    const QByteArray type = QStorageInfo(root).fileSystemType().toLower();
    for (const char *net : {"nfs", "cifs", "smb", "fuse", "9p", "afp", "webdav", "davfs", "ceph", "afs", "virtiofs", "vboxsf"})
        if (type.startsWith(net))
            return type != "fuseblk"; // an ordinary NTFS disk
    return false;
#endif
}

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
// These systems watch the whole tree at once, but do not follow links out of it.
bool leadsOutside(const QString &root, const QByteArray &folder)
{
    const QString real = QFileInfo(QString::fromUtf8(folder)).canonicalFilePath();
    return real != root && !real.startsWith(root.endsWith(u'/') ? root : root + u'/');
}
#endif

} // namespace

#if defined(Q_OS_WIN)

struct FolderWatch::Private {
    QString root;
    HANDLE changes = INVALID_HANDLE_VALUE, quit = nullptr;
    std::atomic<bool> ok{false};
    std::thread thread;
};

FolderWatch::FolderWatch(const QString &root, std::function<void()> changed) : d(new Private)
{
    d->root = QFileInfo(root).canonicalFilePath();
    const QString native = QDir::toNativeSeparators(root);
    d->changes = FindFirstChangeNotificationW(reinterpret_cast<const wchar_t *>(native.utf16()), TRUE,
                                              FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
    d->quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (d->changes == INVALID_HANDLE_VALUE || !d->quit)
        return;
    d->ok = !isRemote(root);
    d->thread = std::thread([p = d.get(), changed = std::move(changed)] {
        const HANDLE both[] = {p->quit, p->changes};
        while (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            changed();
            if (!FindNextChangeNotification(p->changes)) {
                p->ok = false;
                return;
            }
        }
    });
}

FolderWatch::~FolderWatch()
{
    if (d->thread.joinable()) {
        SetEvent(d->quit);
        d->thread.join();
    }
    if (d->changes != INVALID_HANDLE_VALUE)
        FindCloseChangeNotification(d->changes);
    if (d->quit)
        CloseHandle(d->quit);
}

void FolderWatch::add(const QByteArray &folder)
{
    if (leadsOutside(d->root, folder))
        d->ok = false;
}

#elif defined(Q_OS_MACOS)

struct FolderWatch::Private {
    QString root;
    std::function<void()> changed;
    dispatch_queue_t queue = nullptr;
    FSEventStreamRef stream = nullptr;
    std::atomic<bool> ok{false};
};

FolderWatch::FolderWatch(const QString &root, std::function<void()> changed) : d(new Private)
{
    d->root = QFileInfo(root).canonicalFilePath();
    d->changed = std::move(changed);
    const CFStringRef path = root.toCFString();
    const CFArrayRef paths = CFArrayCreate(nullptr, reinterpret_cast<const void **>(const_cast<CFStringRef *>(&path)), 1, &kCFTypeArrayCallBacks);
    FSEventStreamContext context{0, d.get(), nullptr, nullptr, nullptr};
    d->stream = FSEventStreamCreate(nullptr, [](ConstFSEventStreamRef, void *data, size_t, void *, const FSEventStreamEventFlags *, const FSEventStreamEventId *) {
        static_cast<Private *>(data)->changed();
    }, &context, paths, kFSEventStreamEventIdSinceNow, 1.0, kFSEventStreamCreateFlagWatchRoot);
    CFRelease(paths);
    CFRelease(path);
    if (!d->stream)
        return;
    d->queue = dispatch_queue_create("dornix.jukebox.watch", nullptr);
    FSEventStreamSetDispatchQueue(d->stream, d->queue);
    d->ok = FSEventStreamStart(d->stream) && !isRemote(root);
}

FolderWatch::~FolderWatch()
{
    if (!d->stream)
        return;
    FSEventStreamStop(d->stream);
    FSEventStreamInvalidate(d->stream);
    dispatch_sync_f(d->queue, nullptr, [](void *) { }); // a call that has already begun
    FSEventStreamRelease(d->stream);
    dispatch_release(d->queue);
}

void FolderWatch::add(const QByteArray &folder)
{
    if (leadsOutside(d->root, folder))
        d->ok = false;
}

#else

struct FolderWatch::Private {
    int notify = -1, quit = -1;
    std::atomic<bool> ok{false};
    std::thread thread;
};

FolderWatch::FolderWatch(const QString &root, std::function<void()> changed) : d(new Private)
{
    d->notify = ::inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    d->quit = ::eventfd(0, EFD_CLOEXEC);
    if (d->notify < 0 || d->quit < 0)
        return;
    d->ok = !isRemote(root);
    d->thread = std::thread([p = d.get(), changed = std::move(changed)] {
        alignas(inotify_event) char buffer[16384];
        pollfd both[] = {{p->quit, POLLIN, 0}, {p->notify, POLLIN, 0}};
        for (;;) {
            if (::poll(both, 2, -1) < 0) {
                if (errno == EINTR)
                    continue;
                p->ok = false;
                return;
            }
            if (both[0].revents)
                return;
            bool news = false;
            while (::read(p->notify, buffer, sizeof buffer) > 0) // what exactly has changed will be seen by the scan
                news = true;
            if (news)
                changed();
        }
    });
}

FolderWatch::~FolderWatch()
{
    if (d->thread.joinable()) {
        const quint64 one = 1;
        [[maybe_unused]] const auto n = ::write(d->quit, &one, sizeof one);
        d->thread.join();
    }
    for (const int fd : {d->notify, d->quit})
        if (fd >= 0)
            ::close(fd);
}

void FolderWatch::add(const QByteArray &folder)
{
    if (d->notify >= 0 && ::inotify_add_watch(d->notify, folder.constData(), IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR) < 0 && errno != ENOENT && errno != ENOTDIR && errno != EACCES)
        d->ok = false; // the limit of the system is reached: look for changes the old way
}

#endif

bool FolderWatch::reliable() const { return d->ok; }
