#pragma once
#include <QByteArray>
#include <QFile>
#include <QString>

// Linux keeps file names as plain bytes. Old disks hold names in cp1251, which are not valid UTF-8,
// and Qt loses them. Here every foreign byte becomes a private character, so that the path survives
// the whole way to the decoder and can be turned back into the very same bytes.
QString nameFromBytes(const QByteArray &name);
// The path for FFmpeg and mpv.
QByteArray nativePath(const QString &path);
// The name for people: foreign bytes are read as cp1251.
QString readableName(const QString &name);
// QFile::open for reading that also understands such paths.
bool openForReading(QFile &file, const QString &path);
