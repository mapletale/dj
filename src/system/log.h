#pragma once
#include <QString>

// A small diary next to the settings: jukebox.log, at most two files of one megabyte.
void openLog(const QString &home);
void logLine(const QString &text);
