/**
 * @file ms_timer.hpp
 * @brief Одноразовый таймаут по time_t (мс, wrap-safe) и ReplyTimer (попытки + waiting).
 *
 * `_expires_ms == 0` — остановлен (`kStopped`): обнулённый объект = остановлен.
 * Внешний монотонный счётчик modulo 2^32; опрашивать до истечения полу-кольца
 * после deadline. При попадании deadline в 0 срабатывание на 1 мс позже.
 * start/startOnce возвращают false без изменения состояния при отказе.
 */

// Imported from gleykinmyu/Embedded@b6ec7a4da2e4b620dd20eeb3b28c6c9a4ac42a11, libs/Interfaces/ms_timer.hpp.
// Adapted: bounded durations and attempts, explicit start result.
#pragma once

#include <cstdint>

namespace MISC {

/** Момент и длительность в миллисекундах. Ширина — у таймера, снаружи не выбирается. */
using time_t = std::uint32_t;

class MsTimer {
public:
    static constexpr time_t kStopped = 0u;
    static constexpr time_t kHalfModulus = time_t{1} << 31;
    // Leave room for the original +1 ms adjustment at the zero sentinel.
    static constexpr time_t kMaxDuration = kHalfModulus - 2u;

    constexpr MsTimer() noexcept = default;

    [[nodiscard]] constexpr bool isRunning() const noexcept { return _expires_ms != kStopped; }

    void stop() noexcept { _expires_ms = kStopped; }

    /** `_expires_ms = now_ms + duration_ms`; попадание на kStopped → +1 мс. */
    [[nodiscard]] bool start(time_t now_ms, time_t duration_ms) noexcept
    {
        if (duration_ms > kMaxDuration) return false;
        const time_t t = now_ms + duration_ms;
        _expires_ms = (t == kStopped) ? t + 1u : t;
        return true;
    }

    /** Start только если stopped; false если уже running или длительность недопустима. */
    [[nodiscard]] bool startOnce(time_t now_ms, time_t duration_ms) noexcept
    {
        return !isRunning() && start(now_ms, duration_ms);
    }

    /** true — timeout истёк (полу-кольцо time_t). */
    [[nodiscard]] bool timedOut(time_t now_ms) const noexcept
    {
        if (!isRunning()) {
            return false;
        }
        return (now_ms - _expires_ms) < kHalfModulus;
    }

private:
    time_t _expires_ms = kStopped;
};

/**
 * MsTimer + лимит попыток + флаг «ждём ответ».
 * start → ++attempts + T (+ isWaiting по умолчанию).
 * Первое окно: clear + start(..., false); miss/retry: сначала isAttemptsOver, потом start.
 */
class ReplyTimer {
public:
    explicit ReplyTimer(uint8_t max_attempts) noexcept
        : _max_attempts(max_attempts)
    {}

    void clear() noexcept
    {
        _waiting = false;
        _attempts = 0;
        _timer.stop();
    }

    /** Ждём ответ. Пока таймер не запущен, ожидания нет. */

    //Таймер запущен пока ждем ответ на свой запрос. Если нужно окно тишины, то запускаем таймер с waiting = false.
    [[nodiscard]] bool isWaiting() const noexcept { return _waiting && _timer.isRunning(); }
    [[nodiscard]] uint8_t attempts() const noexcept { return _attempts; }
    [[nodiscard]] bool isRunning() const noexcept { return _timer.isRunning(); }

    /** ++attempts, старт T; waiting — ждать ответ (false = окно тишины / miss). */
    [[nodiscard]] bool start(time_t now_ms, time_t timeout_ms, bool waiting = true) noexcept
    {
        if (isAttemptsOver() || !_timer.start(now_ms, timeout_ms)) return false;
        ++_attempts;
        _waiting = waiting;
        return true;
    }

    /** Продлить T без ++attempts (например multi-byte тело, пока ждём Ack). */
    [[nodiscard]] bool extend(time_t now_ms, time_t timeout_ms) noexcept
    {
        return isWaiting() && _timer.start(now_ms, timeout_ms);
    }

    [[nodiscard]] bool timedOut(time_t now_ms) const noexcept
    {
        return _timer.timedOut(now_ms);
    }

    [[nodiscard]] bool isAttemptsOver() const noexcept
    {
        return _attempts >= _max_attempts;
    }

private:
    MsTimer _timer{};
    uint8_t _max_attempts = 1;
    uint8_t _attempts = 0;
    bool _waiting = false;
};

} // namespace MISC
