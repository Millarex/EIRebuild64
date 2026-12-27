#pragma once

namespace Navigation {
struct DetourRetry {
    unsigned attempts = 0;
    unsigned failedAt = 0;
    bool hit = false;
    void Hit() { if (attempts) hit = true; }

    bool Schedule(unsigned tick, bool allowed) {
        if (!allowed || attempts >= 3) return false;
        ++attempts;
        failedAt = tick;
        return true;
    }
    enum class Action { Proceed, Wait, Cancel };
    Action Decide(unsigned tick, bool allowed) const {
        if (!attempts) return Action::Proceed;
        if (!allowed || hit) return Action::Cancel;
        constexpr unsigned delays[] = {20,55,110};
        return tick - failedAt < delays[attempts-1] ? Action::Wait : Action::Proceed;
    }
};
}
