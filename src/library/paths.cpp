#include "paths.h"

#include "text.h"

#include <QStringDecoder>
#include <algorithm>

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
#include <fcntl.h>
#endif

namespace {

constexpr char16_t kForeign = 0xF700; // plus the byte, 0x80..0xFF
bool isForeign(QChar c) { return c.unicode() >= kForeign + 0x80 && c.unicode() <= kForeign + 0xFF; }
bool hasForeign(const QString &s) { return std::any_of(s.begin(), s.end(), isForeign); }

} // namespace

QString nameFromBytes(const QByteArray &name)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = decoder(name);
    if (!decoder.hasError() && !hasForeign(s))
        return s;
    QString out;
    out.reserve(name.size());
    for (const char ch : name) {
        const auto b = static_cast<unsigned char>(ch);
        out += QChar(b < 0x80 ? char16_t(b) : char16_t(kForeign + b));
    }
    return out;
}

QByteArray nativePath(const QString &path)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    if (hasForeign(path)) {
        QByteArray out;
        for (qsizetype i = 0; i < path.size();) {
            if (isForeign(path[i])) {
                out += char(path[i++].unicode() - kForeign);
                continue;
            }
            const qsizetype from = i;
            while (i < path.size() && !isForeign(path[i]))
                ++i;
            out += path.mid(from, i - from).toUtf8();
        }
        return out;
    }
#endif
    return path.toUtf8();
}

QString readableName(const QString &name)
{
    if (!hasForeign(name))
        return name;
    QString out;
    out.reserve(name.size());
    for (const QChar c : name)
        out += isForeign(c) ? fromCp1251(QByteArray(1, char(c.unicode() - kForeign))) : QString(c);
    return out;
}

bool openForReading(QFile &file, const QString &path)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    if (hasForeign(path)) {
        const int fd = ::open(nativePath(path).constData(), O_RDONLY | O_CLOEXEC);
        return fd >= 0 && file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle);
    }
#endif
    file.setFileName(path);
    return file.open(QIODevice::ReadOnly);
}
