#include "sounds.h"

#include "miniaudio_config.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <numbers>
#include <random>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr int kRate = 48000;
constexpr double kTau = 2 * std::numbers::pi;
using Clock = std::chrono::steady_clock;
using Wave = std::vector<float>;

struct Dice {
    std::minstd_rand engine{20251225};
    double unit() { return std::uniform_real_distribution<>(0, 1)(engine); }
    double noise() { return unit() * 2 - 1; }
};

Wave thud(Dice &dice, double seconds, double freq, double decay, double level)
{
    Wave d(size_t(seconds * kRate));
    double lp = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        const double s = double(i) / kRate;
        lp += (dice.noise() - lp) * 0.12;
        const double tail = std::min(1.0, double(d.size() - i) / (0.004 * kRate));
        d[i] = float((std::sin(kTau * freq * s * (1 - s * 1.5)) * 0.7 + lp * 0.9) * std::exp(-s * decay) * level * tail);
    }
    return d;
}

Wave crackle(Dice &dice)
{
    Wave d(size_t(2.2 * kRate));
    double lp = 0, pop = 0, rumble = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        const double s = double(i) / kRate;
        const double env = std::min(1.0, s * 12) * std::min(1.0, double(d.size() - i) / kRate / 0.5);
        lp += (dice.noise() - lp) * 0.35;
        rumble += (dice.noise() - rumble) * 0.004;
        if (dice.unit() < 26.0 / kRate)
            pop = dice.noise() * std::pow(dice.unit(), 3) * 0.5;
        pop *= 0.72;
        double v = (lp * 0.012 + rumble * 0.1 + pop * 0.35) * env;
        if (s < 0.09) // the needle touching the groove
            v += std::sin(s * kTau * 62) * std::exp(-s * 45) * 0.16 + dice.noise() * std::exp(-s * 160) * 0.05;
        d[i] = float(v);
    }
    return d;
}

Wave whirr(Dice &dice)
{
    constexpr double length = 0.95;
    Wave d(size_t(length * kRate));
    double lp = 0;
    for (size_t i = 0; i < d.size(); ++i) {
        const double s = double(i) / kRate;
        const double env = std::min(1.0, s * 8) * std::min(1.0, (length - s) * 6);
        lp += (dice.noise() - lp) * 0.05;
        const double f = 92 + 14 * std::min(1.0, s * 3);
        const double tooth = std::fmod(s * 23, 1);
        d[i] = float((std::sin(kTau * f * s) * 0.018 + std::sin(kTau * f * 2.01 * s) * 0.01 + lp * 0.05
                      + dice.noise() * std::exp(-tooth * 40) * 0.012) * env);
    }
    return d;
}

} // namespace

struct Sounds::Private {
    struct Voice {
        const Wave *wave;
        size_t at;
        float gain;
        Clock::time_point asked;
    };

    std::array<Wave, Count> waves;
    std::mutex mutex;
    std::condition_variable wake;
    std::vector<Voice> voices;
    Clock::time_point lastUse{}, retry{}; // retry: do not bother a missing device before
    std::chrono::seconds pause{3};
    bool wanted = false, quit = false, open = false;
    std::atomic<bool> lost{false};
    ma_device device{};
    std::thread keeper;

    static void render(ma_device *dev, void *out, const void *, ma_uint32 frames)
    {
        auto *d = static_cast<Private *>(dev->pUserData);
        auto *f = static_cast<float *>(out);
        std::fill_n(f, frames * 2, 0.f);
        const std::lock_guard lock(d->mutex);
        for (Voice &v : d->voices) {
            const size_t n = std::min<size_t>(frames, v.wave->size() - v.at);
            for (size_t i = 0; i < n; ++i) {
                const float s = (*v.wave)[v.at + i] * v.gain;
                f[i * 2] += s;
                f[i * 2 + 1] += s;
            }
            v.at += n;
        }
        std::erase_if(d->voices, [](const Voice &v) { return v.at >= v.wave->size(); });
    }

    // Opening a sound device may take a while, so it happens here and not in the window.
    // It is closed again when the mechanism has been quiet for some time.
    void keep()
    {
        std::unique_lock lock(mutex);
        while (!quit) {
            wake.wait_for(lock, std::chrono::seconds(open ? 1 : 3600), [this] { return quit || wanted; });
            if (quit)
                break;
            if (open && (lost || (voices.empty() && Clock::now() - lastUse > std::chrono::seconds(20)))) {
                open = false;
                lock.unlock();
                ma_device_uninit(&device);
                lock.lock();
            }
            if (!std::exchange(wanted, false) || open)
                continue;
            if (Clock::now() < retry) {
                voices.clear();
                continue;
            }
            lock.unlock();
            ma_device_config config = ma_device_config_init(ma_device_type_playback);
            config.playback.format = ma_format_f32;
            config.playback.channels = 2;
            config.sampleRate = kRate;
            config.dataCallback = render;
            config.pUserData = this;
            config.notificationCallback = [](const ma_device_notification *n) {
                if (n->type == ma_device_notification_type_stopped)
                    static_cast<Private *>(n->pDevice->pUserData)->lost = true;
            };
            lost = false;
            bool ok = ma_device_init(nullptr, &config, &device) == MA_SUCCESS;
            if (ok && ma_device_start(&device) != MA_SUCCESS) {
                ma_device_uninit(&device);
                ok = false;
            }
            lock.lock();
            open = ok;
            // Ever longer pauses: every failure costs PulseAudio's library a little memory.
            pause = ok ? std::chrono::seconds(3) : std::min(pause * 2, std::chrono::seconds(300));
            if (!ok)
                retry = Clock::now() + pause;
            // A click that comes too late is worse than none.
            const auto late = Clock::now() - std::chrono::milliseconds(250);
            std::erase_if(voices, [&](const Voice &v) { return !ok || (v.at == 0 && v.asked < late); });
        }
        if (open) {
            lock.unlock();
            ma_device_uninit(&device);
        }
    }
};

Sounds::Sounds() : d(new Private)
{
    Dice dice;
    d->waves[Key] = thud(dice, 0.16, 150, 38, 0.34);
    d->waves[Flip] = thud(dice, 0.05, 420, 120, 0.07);
    d->waves[Land] = thud(dice, 0.3, 74, 20, 0.3);
    d->waves[Lift] = thud(dice, 0.12, 240, 60, 0.12);
    d->waves[Whirr] = whirr(dice);
    d->waves[Needle] = crackle(dice);
    d->keeper = std::thread([this] { d->keep(); });
}

Sounds::~Sounds()
{
    {
        const std::lock_guard lock(d->mutex);
        d->quit = true;
    }
    d->wake.notify_all();
    d->keeper.join();
}

void Sounds::play(Name name, double volume)
{
    {
        const std::lock_guard lock(d->mutex);
        if (d->voices.size() > 16)
            return;
        d->lastUse = Clock::now();
        d->voices.push_back({&d->waves[name], 0, float(std::max(0.08, volume * volume)), d->lastUse});
        d->wanted = true;
    }
    d->wake.notify_all();
}
