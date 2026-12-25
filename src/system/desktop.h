#pragma once
#include <QObject>
#include <memory>

// What the desktop has to know about a running record: do not fall asleep, and where to send
// the media keys (on Linux they come through MPRIS, elsewhere straight to the window).
class Desktop : public QObject
{
    Q_OBJECT
public:
    explicit Desktop(QObject *parent = nullptr);
    ~Desktop() override;

    enum class State { Stopped, Paused, Playing };
    void update(State state, const QString &title = {}, const QString &artist = {}, const QString &album = {});

signals:
    void mediaKey(int qtKey);
    void raise();

private:
    void keepAwake(bool on);
    struct Private;
    std::unique_ptr<Private> d;
};
