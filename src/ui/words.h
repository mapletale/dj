#pragma once
#include <QString>

// Every word on the machine, in Russian or English.
struct Words {
    QString play, stop, various, unknown, service, folder, noFolder, pick, sounds, endless, help, looking, left,
        nothing, nothingHint, gone, goneHint, empty, emptyHint, unreadable, noAudio, volume, rpm33, rpm45, stereo;
};

const Words &words();
void chooseLanguage(const QString &locale);
