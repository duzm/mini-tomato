#pragma once
#include <cstdint>
namespace tomato {
// Deadline-based timing includes time spent asleep; UI scheduling cannot add drift.
struct Timer {
    bool active = false, isBreak = false;
    std::uint64_t deadline = 0;
    void Start(bool rest, std::uint64_t now, std::uint64_t duration) { active = true; isBreak = rest; deadline = now + duration; }
    void Stop() { active = false; }
    std::uint64_t Remaining(std::uint64_t now) const { return !active || now >= deadline ? 0 : (deadline-now+999)/1000; }
    bool Expired(std::uint64_t now) const { return active && now >= deadline; }
};
}
