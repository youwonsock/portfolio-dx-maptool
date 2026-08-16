#pragma once

#include <algorithm>
#include <cstdint>

namespace dx
{
struct FixedStepResult
{
    std::uint32_t steps = 0;
    bool droppedTime = false;
};

class FixedStepScheduler
{
public:
    explicit FixedStepScheduler(double stepSeconds = 1.0 / 60.0,
                                std::uint32_t maximumCatchUpSteps = 5)
        : stepSeconds_(stepSeconds), maximumCatchUpSteps_(maximumCatchUpSteps) {}

    template <typename Callback>
    FixedStepResult Advance(double frameSeconds, Callback&& callback)
    {
        accumulator_ += (std::clamp)(frameSeconds, 0.0, 0.25);
        FixedStepResult result;
        while (accumulator_ >= stepSeconds_ && result.steps < maximumCatchUpSteps_)
        {
            callback(stepSeconds_);
            accumulator_ -= stepSeconds_;
            ++result.steps;
        }
        if (accumulator_ >= stepSeconds_)
        {
            accumulator_ = 0.0;
            result.droppedTime = true;
        }
        return result;
    }

    [[nodiscard]] double StepSeconds() const noexcept { return stepSeconds_; }
    [[nodiscard]] double Alpha() const noexcept { return accumulator_ / stepSeconds_; }
    void Reset() noexcept { accumulator_ = 0.0; }

private:
    double stepSeconds_;
    std::uint32_t maximumCatchUpSteps_;
    double accumulator_ = 0.0;
};
} // namespace dx
