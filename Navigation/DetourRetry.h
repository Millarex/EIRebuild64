#pragma once

namespace Navigation {
struct DetourRetry {
    unsigned attempts = 0;
    unsigned failedAt = 0;

    bool Schedule(unsigned tick, bool allowed) {
        if (!allowed || attempts >= 3) return false;
        ++attempts;
        failedAt = tick;
        return true;
    }
    enum class Action { Proceed, Wait, Cancel };
    Action Decide(unsigned tick, bool allowed) const {
        if (!attempts) return Action::Proceed;
        if (!allowed) return Action::Cancel;
        return tick - failedAt < 6 ? Action::Wait : Action::Proceed;
    }
};
}
