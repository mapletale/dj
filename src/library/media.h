#pragma once
#include "shelver.h"

#include <QByteArray>

// Reads one music file with FFmpeg. Used only inside the librarian process, so a file that
// crashes the decoder cannot take the jukebox down.

enum class ProbeResult { Ok, NotMusic, DiskError };

ProbeResult probeMedia(const QString &path, MediaInfo &info);
QByteArray embeddedCover(const QString &path);
