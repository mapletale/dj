#include "words.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace {

const Words russian{
    .play = u"Играть"_s, .stop = u"Стоп"_s, .various = u"Разные исполнители"_s, .unknown = u"Без названия"_s,
    .service = u"Служебная дверца"_s, .folder = u"Папка с музыкой"_s, .noFolder = u"ещё не выбрана"_s, .pick = u"Выбрать папку"_s, .rescan = u"Обновить полку"_s,
    .sounds = u"Звуки механизма"_s, .endless = u"Ставить следующую пластинку"_s,
    .help = u"Листать пластинки: колесо, стрелки или первые буквы имени. Поставить иглу: щелчок по дорожке. Пауза: пробел. Громкость:\u00a0↑\u00a0↓. Настройки: замок внизу справа. Выход: %1."_s,
    .looking = u"Ищу пластинки"_s, .left = u"Осталось файлов: %1"_s, .refreshed = u"Полка обновлена"_s, .records = u"Пластинок: %1"_s,
    .nothing = u"В этой папке нет музыки"_s, .nothingHint = u"Другую папку можно выбрать за служебной дверцей"_s,
    .gone = u"Папка с музыкой недоступна"_s, .goneHint = u"Подключите диск, и пластинки вернутся сами"_s,
    .empty = u"Полка пуста"_s, .emptyHint = u"Выберите папку с музыкой"_s,
    .unreadable = u"Пластинка не читается"_s, .noAudio = u"Нет звукового устройства"_s, .volume = u"Громкость"_s,
    .rpm33 = u"33⅓ об/мин"_s, .rpm45 = u"45 об/мин"_s, .stereo = u"стерео"_s,
};

const Words english{
    .play = u"Play"_s, .stop = u"Stop"_s, .various = u"Various artists"_s, .unknown = u"Untitled"_s,
    .service = u"Service door"_s, .folder = u"Music folder"_s, .noFolder = u"not chosen yet"_s, .pick = u"Choose folder"_s, .rescan = u"Refresh shelf"_s,
    .sounds = u"Mechanical sounds"_s, .endless = u"Put on the next record"_s,
    .help = u"Flip through records: wheel, arrows, or type a name. Drop the needle: click a groove. Pause: space. Volume:\u00a0↑\u00a0↓. Settings: the lock at the bottom right. Quit: %1."_s,
    .looking = u"Looking for records"_s, .left = u"Files left: %1"_s, .refreshed = u"The shelf is up to date"_s, .records = u"Records: %1"_s,
    .nothing = u"No music in this folder"_s, .nothingHint = u"Choose another one behind the service door"_s,
    .gone = u"The music folder is out of reach"_s, .goneHint = u"Connect the drive and the records will return"_s,
    .empty = u"The shelf is empty"_s, .emptyHint = u"Choose a music folder"_s,
    .unreadable = u"This record cannot be read"_s, .noAudio = u"No sound device"_s, .volume = u"Volume"_s,
    .rpm33 = u"33⅓ RPM"_s, .rpm45 = u"45 RPM"_s, .stereo = u"stereo"_s,
};

const Words *current = &russian;

} // namespace

const Words &words() { return *current; }

void chooseLanguage(const QString &locale)
{
    static const QRegularExpression re(u"^(ru|uk|be|kk|ky|uz|tg|hy|az)\\b"_s, QRegularExpression::CaseInsensitiveOption);
    current = re.match(locale).hasMatch() ? &russian : &english;
}
