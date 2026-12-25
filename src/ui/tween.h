#pragma once
#include <QtGlobal>
#include <array>
#include <cmath>
#include <optional>

using Ease = double (*)(double);
namespace ease {
inline double io(double t) { return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2; }
inline double out(double t) { return 1 - std::pow(1 - t, 3); }
inline double in(double t) { return t * t * t; }
} // namespace ease

// A number that glides. Retargeting mid-flight starts from wherever the value is now.
class Glide
{
public:
    Glide(double v = 0) : m_value(v) { }
    operator double() const { return m_value; }
    bool moving() const { return m_moving; }
    void set(double v) { m_value = v; m_moving = false; }
    void to(double target, double now, double ms, Ease fn = ease::io, double delay = 0)
    {
        m_target = target;
        m_begin = now + delay;
        m_ms = ms;
        m_fn = fn;
        m_moving = true;
        m_from.reset();
    }
    void step(double now)
    {
        if (!m_moving || now < m_begin)
            return;
        if (!m_from)
            m_from = m_value;
        const double p = qMin(1.0, (now - m_begin) / m_ms);
        m_value = p >= 1 ? m_target : *m_from + (m_target - *m_from) * m_fn(p);
        m_moving = p < 1;
    }

private:
    double m_value, m_target = 0, m_begin = 0, m_ms = 1;
    std::optional<double> m_from;
    Ease m_fn = ease::io;
    bool m_moving = false;
};
