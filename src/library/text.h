#pragma once
#include <QByteArray>
#include <QString>

// Tags in the wild lie about their encoding. Turn raw bytes into readable text.
QString decodeText(const QByteArray &bytes);
// A whole text file (a cue sheet): BOM, UTF-8, UTF-16, then cp1251.
QString decodeFile(const QByteArray &bytes);
// Cyrillic cp1251 text that some program labelled Latin-1: "Ïåñíÿ" -> "Песня".
QString repairMojibake(const QString &s);
QString fromCp1251(const QByteArray &bytes);
