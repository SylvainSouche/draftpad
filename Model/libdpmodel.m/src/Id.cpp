// Identifiers: made in order of time, and as text.
#include <dp/Error.h>
#include <dp/Id.h>

#include <chrono>
#include <mutex>
#include <random>
#include <thread>

namespace dp {

namespace {

/// 2026-01-01T00:00:00Z, in milliseconds since the Unix epoch.
constexpr std::int64_t kEpochMs = 1767225600000;

std::int64_t nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(
               system_clock::now().time_since_epoch())
               .count() -
           kEpochMs;
}

} // namespace

// @impl 0f87-6b19-6599-2274
Id IdGenerator::next()
{
    static std::mutex mutex;
    static const Id node = std::random_device{}() & 0x3ff;
    static std::int64_t lastMs = -1;
    static Id sequence = 0;

    std::lock_guard lock(mutex);
    std::int64_t ms = nowMs();
    if (ms < lastMs)
        ms = lastMs; // the clock went back: stay monotonic
    if (ms == lastMs) {
        sequence = (sequence + 1) & 0xfff;
        if (sequence == 0) // sequence exhausted: wait for the next ms
            while ((ms = nowMs()) <= lastMs)
                std::this_thread::yield();
    } else {
        sequence = 0;
    }
    lastMs = ms;
    return (Id(ms) << 22) | (node << 12) | sequence;
}

// @impl 0f87-6b19-6599-2274
std::string idToString(Id id) { return std::to_string(id); }

Id idFromString(const std::string &text)
{
    if (text.empty() || text.size() > 20 ||
        text.find_first_not_of("0123456789") != std::string::npos)
        throw Error("bad-id", "not an identifier: '" + text + "'");
    try {
        return std::stoull(text);
    } catch (const std::exception &) {
        throw Error("bad-id", "identifier out of range: " + text);
    }
}

} // namespace dp
