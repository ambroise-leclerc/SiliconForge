#pragma once

#include "Seed.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>  // Before windows.h, which would otherwise bring the older winsock.h.
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/random.h>
#endif
#endif

/// The sessions of the service (ADR 0012, decision 3): each one is named by the URL /s/<id>/, and the identifier alone
/// gives access to it. The store creates the identifiers, keeps the sessions that were handed out but never opened in
/// memory, and the opened ones in a directory of their own under <data>/sessions/, which it purges after a period without
/// activity. Every step of a session's creation is bounded, since creating one needs no authentication.
namespace siliconforge::app::session {

/// Characters of an identifier: base32 in lower case (RFC 4648 alphabet), which survives a copy by hand and the tools
/// that change the case.
inline constexpr std::string_view alphabet = "abcdefghijklmnopqrstuvwxyz234567";
/// 128 random bits written in base32: 26 characters, without padding.
inline constexpr std::size_t idLength = 26;

/// `count` bytes from the random generator of the system, which is cryptographic (std::random_device is not
/// guaranteed to be). Throws when the system cannot give them.
inline void randomBytes(std::uint8_t* bytes, std::size_t count) {
#if defined(_WIN32)
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, bytes, static_cast<ULONG>(count), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw std::runtime_error("The system gave no random bytes for a session identifier");
#else
    if (getentropy(bytes, count) != 0)
        throw std::runtime_error("The system gave no random bytes for a session identifier");
#endif
}

/// A new identifier: 128 bits from the system's generator, in base32 (26 characters of `alphabet`).
[[nodiscard]] inline std::string newId() {
    std::array<std::uint8_t, 16> bytes{};
    randomBytes(bytes.data(), bytes.size());
    std::string id;
    id.reserve(idLength);
    unsigned buffer = 0, bits = 0;
    for (const auto byte : bytes) {
        buffer = (buffer << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            id += alphabet[(buffer >> bits) & 31];
        }
    }
    if (bits > 0)
        id += alphabet[(buffer << (5 - bits)) & 31];
    return id;
}

/// Whether `id` has the form of an identifier. Only the form: a session exists only when the store created it.
[[nodiscard]] inline bool wellFormed(std::string_view id) {
    return id.size() == idLength && std::ranges::all_of(id, [](char c) { return alphabet.find(c) != std::string_view::npos; });
}

/// The bounds of the store; the defaults are those of ADR 0012.
struct StoreLimits {
    std::size_t          maxPending{1024};           ///< Sessions handed out and never opened, kept in memory.
    std::chrono::seconds pendingLife{10 * 60};       ///< How long such a session waits for its first page.
    std::size_t          maxStored{10'000};          ///< Sessions with a directory.
    std::chrono::hours   retention{24 * 30};         ///< A session unused for that long is purged.
};

/// Why a session cannot be opened.
enum class Refusal {
    unknown,  ///< Never created, forgotten while it waited, or purged.
    full,     ///< The store holds as many sessions as it may.
    failed,   ///< Its directory cannot be written.
};

/// The identifiers and the directories of the sessions. Thread-safe: sessions are handed out by an HTTP route, opened
/// by the server thread and purged by a thread of their own.
class Store {
public:
    using Clock = std::chrono::steady_clock;
    using FileTime = std::filesystem::file_time_type;

    /// The file whose date is the last activity of a session.
    static constexpr std::string_view sessionFile = "session.json";

    /// `root` holds a directory per session (<data>/sessions); it is created if needed. Throws when it cannot be.
    explicit Store(std::filesystem::path root, StoreLimits bounds = {}) : directory(std::move(root)), bounds(bounds) {
        std::filesystem::create_directories(directory);
        for (const auto& entry : std::filesystem::directory_iterator{directory})
            if (entry.is_directory() && wellFormed(entry.path().filename().string()))
                ++stored;
    }

    [[nodiscard]] const StoreLimits& limits() const { return bounds; }
    [[nodiscard]] const std::filesystem::path& root() const { return directory; }

    /// Hands out a new session: it waits in memory for its first page, and costs nothing else. Beyond `maxPending`, the
    /// one that waited longest is forgotten.
    [[nodiscard]] std::string create(Clock::time_point now) {
        auto id = newId();
        std::scoped_lock lock{mutex};
        expire(now);
        while (pending.size() >= bounds.maxPending && !pending.empty())
            pending.erase(std::ranges::min_element(pending, {}, [](const auto& entry) { return entry.second; }));
        if (bounds.maxPending > 0)
            pending.insert_or_assign(id, now);
        return id;
    }

    /// Whether a page of /s/<id>/ belongs to a session: one that waits for its first page or one with a directory.
    [[nodiscard]] bool exists(std::string_view id, Clock::time_point now) {
        if (!wellFormed(id))
            return false;
        std::scoped_lock lock{mutex};
        expire(now);
        return pending.contains(id) || std::filesystem::is_directory(path(id));
    }

    /// Whether `id` waits for its first page: handed out, neither opened nor forgotten yet.
    [[nodiscard]] bool waiting(std::string_view id, Clock::time_point now) {
        std::scoped_lock lock{mutex};
        expire(now);
        return pending.contains(id);
    }

    /// Opens a session for its emulation: a waiting session gets its directory, seeded with the examples (Seed.hpp), and
    /// leaves the memory; one with a directory is dated again. The session is then in use until as many release() as
    /// open(), and no purge removes it: an emulation that stops late releases its own opening, not a later one's.
    /// Returns its directory.
    [[nodiscard]] std::expected<std::filesystem::path, Refusal> open(std::string_view id, Clock::time_point now) {
        if (!wellFormed(id))
            return std::unexpected(Refusal::unknown);
        std::scoped_lock lock{mutex};
        expire(now);
        const auto where = path(id);
        if (const auto waiting = pending.find(id); waiting != pending.end()) {
            if (stored >= bounds.maxStored)
                return std::unexpected(Refusal::full);
            std::error_code error;
            std::filesystem::create_directories(where, error);
            if (error || !seed::fill(where) || !date(where, true)) {
                std::filesystem::remove_all(where, error);
                return std::unexpected(Refusal::failed);
            }
            pending.erase(waiting);
            ++stored;
        } else if (!std::filesystem::is_directory(where))
            return std::unexpected(Refusal::unknown);
        else
            (void)date(where, false);
        ++inUse[std::string{id}];
        return where;
    }

    /// An emulation of the session stopped: the session is dated with its last activity, and may be purged once no
    /// other opening holds it.
    void release(std::string_view id) {
        std::scoped_lock lock{mutex};
        if (const auto found = inUse.find(id); found != inUse.end()) {
            if (--found->second == 0)
                inUse.erase(found);
            (void)date(path(id), false);
        }
    }

    /// Removes the sessions unused for `retention` (their date is that of their session.json) and forgets the waiting
    /// ones that expired. A session in use is kept. Returns how many directories were removed.
    std::size_t purge(Clock::time_point now, FileTime fileNow = FileTime::clock::now()) {
        std::vector<std::string> candidates;
        {
            std::scoped_lock lock{mutex};
            expire(now);
        }
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator{directory, error})
            if (const auto name = entry.path().filename().string(); wellFormed(name) && entry.is_directory())
                candidates.push_back(name);
        std::size_t removed = 0;
        for (const auto& id : candidates) {
            std::scoped_lock lock{mutex};  // One at a time, so that opening a session never waits for the whole purge.
            if (inUse.contains(id) || lastActivity(path(id)) > fileNow - bounds.retention)
                continue;
            if (std::filesystem::remove_all(path(id), error) > 0 && !error) {
                ++removed;
                stored = stored > 0 ? stored - 1 : 0;
            }
        }
        return removed;
    }

    [[nodiscard]] std::size_t pendingCount() {
        std::scoped_lock lock{mutex};
        return pending.size();
    }
    [[nodiscard]] std::size_t storedCount() {
        std::scoped_lock lock{mutex};
        return stored;
    }

    /// The directory of a session, whether it exists or not. `id` must be well formed.
    [[nodiscard]] std::filesystem::path path(std::string_view id) const { return directory / std::string{id}; }

private:
    /// Forgets the waiting sessions older than `pendingLife`. The mutex is held.
    void expire(Clock::time_point now) {
        std::erase_if(pending, [&](const auto& entry) { return now - entry.second >= bounds.pendingLife; });
    }

    /// Writes session.json in a new session (atomically: a temporary file, then a rename), or dates it again.
    static bool date(const std::filesystem::path& where, bool create) {
        const auto      file = where / sessionFile;
        std::error_code error;
        if (!create && std::filesystem::exists(file, error)) {
            std::filesystem::last_write_time(file, FileTime::clock::now(), error);
            return !error;
        }
        const auto created = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        const auto temporary = where / (std::string{sessionFile} + ".tmp");
        {
            std::ofstream stream{temporary, std::ios::binary | std::ios::trunc};
            stream << std::format("{{\n  \"format\": 1,\n  \"created\": \"{:%FT%TZ}\"\n}}\n", created);
            if (!stream)
                return false;
        }
        std::filesystem::rename(temporary, file, error);
        return !error;
    }

    /// The date of the last activity of a session: that of its session.json, else of its directory.
    static FileTime lastActivity(const std::filesystem::path& where) {
        std::error_code error;
        auto            time = std::filesystem::last_write_time(where / sessionFile, error);
        if (error)
            time = std::filesystem::last_write_time(where, error);
        return error ? FileTime::min() : time;
    }

    std::filesystem::path directory;
    StoreLimits           bounds;
    std::mutex            mutex;
    std::map<std::string, Clock::time_point, std::less<>> pending;
    std::map<std::string, std::size_t, std::less<>>       inUse;  // Openings not released yet, per session.
    std::size_t                                           stored{0};
};

/// What a refusal says to the person who followed the link.
[[nodiscard]] inline std::string_view describe(Refusal refusal) {
    switch (refusal) {
    case Refusal::unknown: return "This session does not exist, or it expired.";
    case Refusal::full: return "The server is full: it cannot hold another session for now.";
    case Refusal::failed: return "The server cannot store this session.";
    }
    return {};
}

}  // namespace siliconforge::app::session
