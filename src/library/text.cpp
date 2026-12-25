#include "text.h"

#include <QRegularExpression>
#include <QStringDecoder>
#include <optional>

namespace {

std::optional<QString> strictUtf8(const QByteArray &bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = decoder(bytes);
    if (decoder.hasError())
        return std::nullopt;
    return s;
}

// 0x80..0xBF of windows-1251. Everything above is А..я in order.
constexpr char16_t kCp1251[64] = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
};

bool isAccented(QChar c)
{
    const char16_t u = c.unicode();
    return (u >= 0xC0 && u <= 0xFF) || u == 0xA8 || u == 0xB8;
}

QString clean(QString s)
{
    s.replace(QChar(0), QStringLiteral(" / "));
    s.removeIf([](QChar c) {
        const char16_t u = c.unicode();
        return (u >= 1 && u <= 8) || (u >= 0x0B && u <= 0x1F) || u == 0x7F || u == 0xFEFF;
    });
    return s.trimmed();
}

} // namespace

QString fromCp1251(const QByteArray &bytes)
{
    QString s;
    s.reserve(bytes.size());
    for (const char ch : bytes) {
        const auto b = static_cast<unsigned char>(ch);
        if (b < 0x80)
            s += QChar(b);
        else if (b < 0xC0)
            s += QChar(kCp1251[b - 0x80]);
        else
            s += QChar(0x0410 + (b - 0xC0));
    }
    return s;
}

QString repairMojibake(const QString &s)
{
    bool high = false;
    for (const QChar c : s) {
        if (c.unicode() > 0xFF)
            return s;
        high |= c.unicode() >= 0x80;
    }
    if (!high)
        return s;

    const QByteArray bytes = s.toLatin1();
    if (const auto utf = strictUtf8(bytes)) // UTF-8 read as Latin-1
        return *utf;

    // Real Western text has a few accents among plain letters ("Café", "Motörhead").
    // Mislabelled Cyrillic has almost nothing but accented letters.
    static const QRegularExpression word(QStringLiteral("[A-Za-z\\x{a8}\\x{b8}\\x{c0}-\\x{ff}]+"));
    int solid = 0, mixed = 0;
    for (auto it = word.globalMatch(s); it.hasNext();) {
        const QString w = it.next().captured();
        const auto accented = std::count_if(w.begin(), w.end(), isAccented);
        if (accented == w.size())
            solid += w.size() > 1;
        else if (accented > 0)
            ++mixed;
    }
    return solid > 0 && mixed == 0 ? fromCp1251(bytes) : s;
}

QString decodeText(const QByteArray &bytes)
{
    const auto utf = strictUtf8(bytes);
    return clean(repairMojibake(utf ? *utf : fromCp1251(bytes)));
}

QString decodeFile(const QByteArray &bytes)
{
    if (bytes.startsWith("\xff\xfe"))
        return QStringDecoder(QStringDecoder::Utf16LE)(bytes);
    if (bytes.startsWith("\xfe\xff"))
        return QStringDecoder(QStringDecoder::Utf16BE)(bytes);
    const auto utf = strictUtf8(bytes);
    return utf ? *utf : fromCp1251(bytes);
}
