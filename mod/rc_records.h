// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "rc_codex.h"
#include "rc_omp.h"
#include "si/si_store.h"

#include <tlhelp32.h>
#include <thread>

namespace rc::records {

using si::store::EnvVar;
using si::store::Listing;
using si::store::PathKey;
struct Format {
    const char* company;
    const wchar_t* exe;
    int levels;
};
inline constexpr Format kRollout{"codex", L"codex.exe", 3};
inline constexpr Format kMessages{"omp", L"omp.exe", 1};
inline constexpr Format kPi{"pi", nullptr, 1};
using Roots = std::map<std::wstring, const Format*>;

inline std::string Hello(bool approvals) {
    return std::string(R"({"t":"hello","v":1,"visibility":true,"companies":["claude",")") + kRollout.company +
           R"(",")" + kMessages.company + R"(",")" + kPi.company + R"("],"approvals":)" +
           (approvals ? "true}" : "false}");
}
constexpr Ms kQuiet = 30 * 60000, kRetryQuiet = 5 * 60000, kOrphan = 3 * 60000, kKeepDone = 10 * 60000;

template <class F>
void Each(const std::wstring& dir, const wchar_t* mask, F fn) {
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((dir + L"\\" + mask).c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    Listing list(h, FindClose);
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)) continue;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (!fn(fd)) break;
    } while (FindNextFileW(h, &fd));
}

inline std::wstring LocalPath(std::wstring path, const std::wstring& home) {
    path = si::lotmap::TrimJs(path);
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if ((path == L"~" || path.starts_with(L"~\\")) && !home.empty()) path.replace(0, 1, home);
    while (!path.empty() && path.back() == L'\\') path.pop_back();
    if (path.size() <= 3 || path[1] != L':' || path[2] != L'\\' || path.find(L'\0') != path.npos ||
        path.find_first_of(L":*?\"<>|", 2) != path.npos || path.find(L"\\..\\") != path.npos ||
        path.ends_with(L"\\..") || GetDriveTypeW(path.substr(0, 3).c_str()) == DRIVE_REMOTE)
        return {};
    std::wstring normalized(path.size() + 1, L'\0');
    DWORD n = GetFullPathNameW(path.c_str(), DWORD(normalized.size()), normalized.data(), nullptr);
    if (n <= 3 || n >= normalized.size()) return {};
    normalized.resize(n);
    return PathKey(std::move(normalized));
}

// A local drive can still lead out through a junction. Check each component before going deeper.
inline bool LocalFolder(const std::wstring& path) {
    if (path.empty()) return false;
    for (size_t i = 3;; ++i) {
        i = path.find(L'\\', i);
        DWORD attr = GetFileAttributesW(path.substr(0, i).c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
            (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)))
            return false;
        if (i == path.npos) return true;
    }
}

inline std::wstring PiSessionDir(const std::wstring& agent) {
    const auto path = agent + L"\\settings.json";
    constexpr DWORD excluded = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE;
    if (GetFileAttributesW(path.c_str()) & excluded) return {};
    auto file = si::store::OpenRead(path, FILE_FLAG_OPEN_REPARSE_POINT);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!file || !GetFileInformationByHandle(file.get(), &info) || (info.dwFileAttributes & excluded) ||
        info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow > si::store::kSettingsMax)
        return {};
    std::string text(info.nFileSizeLow, '\0');
    DWORD n = 0;
    if (!ReadFile(file.get(), text.data(), DWORD(text.size()), &n, nullptr) || n != text.size()) return {};
    si::json::Doc doc;
    if (!doc.Parse(si::json::TrimLine(text))) return {};
    auto dir = doc.Root()["sessionDir"].Str();
    return dir.size() < si::json::kMaxString ? Widen(dir) : std::wstring{};
}

template <class Env = decltype(&EnvVar)>
Roots Homes(Env env = EnvVar) {
    Roots roots;
    auto home = env(L"USERPROFILE"), local = env(L"LOCALAPPDATA");
    auto add = [&](std::wstring path, const Format& fmt) {
        path = LocalPath(std::move(path), home);
        if (!path.empty() && si::store::IsDir(path)) roots.emplace(std::move(path), &fmt);
    };
    auto dirs = [&](const std::wstring& path, const wchar_t* mask, auto use) {
        Each(path, mask, [&](const WIN32_FIND_DATAW& fd) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) use(path + L"\\" + fd.cFileName);
            return true;
        });
    };
    auto codex = [&](const std::wstring& dir) {
        if (!dir.empty()) add(dir + L"\\sessions", kRollout);
    };
    codex(env(L"CODEX_HOME"));
    if (!home.empty()) {
        codex(home + L"\\.codex");
        dirs(home, L".codex-*", codex);
    }
    if (!local.empty()) dirs(local + L"\\Bloom\\accounts", L"chatgpt-*", codex);
    auto profiles = [&](const std::wstring& root) {
        if (root.empty()) return;
        auto profile = [&](const std::wstring& dir) { add(dir + L"\\agent\\sessions", kMessages); };
        profile(root);
        dirs(root + L"\\profiles", L"*", profile);
    };
    auto standard = LocalPath(home + L"\\.omp", home);
    auto config = env(L"PI_CONFIG_DIR");
    if (!config.empty() && config.front() != L'~' && (config.size() < 2 || config[1] != L':') &&
        config.front() != L'\\' && config.front() != L'/')
        config = home + L"\\" + config;
    config = LocalPath(std::move(config), home);
    profiles(standard);
    if (config != standard) profiles(config);
    // Both CLIs understand these overrides. A known omp tree stays omp even when selected twice.
    auto overrideRoot = [&](std::wstring path) {
        auto key = LocalPath(std::move(path), home);
        if (!LocalFolder(key)) return;
        bool omp = key.find(L"\\.omp\\") != key.npos || (!config.empty() && key.starts_with(config + L"\\"));
        roots.emplace(std::move(key), omp ? &kMessages : &kPi);
    };
    auto agent = [&](const std::wstring& dir) {
        if (!LocalFolder(dir)) return;
        overrideRoot(dir + L"\\sessions");
        overrideRoot(PiSessionDir(dir));
    };
    auto standardAgent = LocalPath(home + L"\\.pi\\agent", home);
    auto otherAgent = LocalPath(env(L"PI_CODING_AGENT_DIR"), home);
    agent(standardAgent);
    if (otherAgent != standardAgent) agent(otherAgent);
    overrideRoot(env(L"PI_CODING_AGENT_SESSION_DIR"));
    return roots;
}

inline bool JsonLines(std::wstring_view leaf) {
    constexpr std::wstring_view ext = L".jsonl";
    return leaf.size() >= ext.size() && CompareStringOrdinal(leaf.data() + leaf.size() - ext.size(), int(ext.size()),
                                                             ext.data(), int(ext.size()), TRUE) == CSTR_EQUAL;
}

inline bool SessionFile(std::wstring_view leaf, const Format& fmt) {
    return &fmt == &kRollout ? leaf.ends_with(L".jsonl") && leaf.starts_with(L"rollout-") : JsonLines(leaf);
}

// Clip the contents of huge JSON strings, not the record. A newline commits the event, even when the
// middle of an image or tool output spanned many reads. Non-string structure has a separate hard limit.
struct Lines {
    static constexpr size_t kStringLimit = 16384;
    std::string line;
    bool discard = false, quoted = false, escape = false, clipped = false;
    size_t bytes = 0, stringLimit = kStringLimit;
    int unicode = 0;

    template <class F>
    void Feed(std::string_view chunk, F emit) {
        for (char c : chunk) {
            if (c == '\n') {
                if (!discard && !line.empty()) emit(std::string_view(line));
                line.clear();
                if (line.capacity() > 32768) std::string().swap(line);
                discard = quoted = escape = false;
                continue;
            }
            if (discard) continue;
            if (line.size() >= 192 * 1024) {
                discard = true;
                continue;
            }
            if (!quoted) {
                if (c == '"') {
                    quoted = true;
                    bytes = 0;
                    clipped = false;
                    unicode = 0;
                }
                line += c;
            } else if (!escape && c == '"') {
                quoted = false;
                line += c;
            } else {
                // Truncate at a string boundary, not halfway through an escape sequence or UTF-8 character.
                if (bytes >= stringLimit && !escape && !unicode && (uint8_t(c) & 0xc0) != 0x80) clipped = true;
                if (!clipped) line += c;
                ++bytes;
                if (unicode) --unicode;
                if (escape && c == 'u') unicode = 4;
                escape = !escape && c == '\\';
            }
        }
    }
};

struct Record {
    explicit Record(const Format* f = nullptr) : format(f) {
        if (f) state.view.company = f->company;
        if (f != &kRollout) pending.stringLimit = si::json::kMaxString;
        state.view.statusFiles = false;
    }
    const Format* format = nullptr;
    Session state;
    MessageState messages;
    Lines pending;
    uint64_t offset = 0;
    si::store::FileStat stamp;
    Ms born = 0;
    bool dirty = true, headless = false, cold = false, superseded = false;

    // A file being written can have an old directory timestamp. Only a complete, dated last
    // record can rule it out. Keep just the stamp of a cold log until it changes again.
    static bool Quiet(HANDLE file, uint64_t size, Ms now, uint64_t& total) {
        std::string buf(size_t(std::min<uint64_t>(size, 8192)), '\0');
        OVERLAPPED where{};
        where.Offset = DWORD(size - buf.size());
        where.OffsetHigh = DWORD((size - buf.size()) >> 32);
        DWORD n = 0;
        if (!ReadFile(file, buf.data(), DWORD(buf.size()), &n, &where)) return false;
        total += n;
        if (n != buf.size() || buf.empty() || buf.back() != '\n') return false;
        buf.pop_back();
        auto pos = buf.rfind('\n');
        if (pos == buf.npos && size > buf.size() + 1) return false;
        auto last = si::json::TrimLine(std::string_view(buf).substr(pos == buf.npos ? 0 : pos + 1));
        auto stamp = si::json::SkimTop(last, "timestamp");
        if (!stamp.whole || !stamp.plain || !stamp.has) return false;
        auto at = si::board::ParseTime(stamp.value);
        return at && now - *at > kQuiet;
    }

    void Line(std::string_view line, Ms now) {
        if (state.skip) return;
        si::json::Doc doc;
        if (!doc.Parse(line)) {
            if (format != &kRollout && !state.meta) state.skip = true;
            return;
        }
        auto o = doc.Root();
        auto stamp = o["timestamp"];
        Ms at = stamp.IsNumber() ? Millis(stamp.Num(), 0) : si::board::ParseTime(stamp.Str()).value_or(0);
        if (format == &kRollout) {
            if (at > now + 60000) return;
            Codex(state, o, at);
            state.view.lastActivity = std::max(state.view.lastActivity, at);
        } else {
            // Never let a later message stand in for the opening, even if its timestamp was invalid.
            Omp(state, messages, o, at > now + 60000 ? 0 : at);
            if (messages.spoken) pending.stringLimit = Lines::kStringLimit;
        }
    }

    // Bounded cold start: the header identifies the session and the last complete events describe the turn.
    // After that the cursor advances for every byte, including bytes of an unfinished line.
    bool Read(const std::wstring& path, Ms now, uint64_t& total, const std::atomic<bool>* stop) {
        dirty = false;
        si::store::FileStat st;
        if (!si::store::StatFile(path, st)) return false;
        if (st.size == offset && st == stamp) return true;
        superseded = false;
        // A replacement may have exactly as many bytes as its predecessor, including an unfinished line.
        if (cold || (offset && (st.size <= offset || CompareFileTime(&st.created, &stamp.created))))
            *this = Record{format};
        const bool checkTitle = offset && messages.titleSlot && !(st == stamp);
        stamp = st;
        if (state.skip || headless) {
            offset = st.size;
            return true;
        }
        auto file = si::store::OpenRead(path, FILE_ATTRIBUTE_NORMAL);
        if (!file) {
            dirty = true;
            return true;
        }
        if (!offset && now - st.mtime > kQuiet && Quiet(file.get(), st.size, now, total)) {
            cold = true;
            offset = st.size;
            return true;
        }
        if (checkTitle) {
            // omp may overwrite its first 256-byte line and append messages in the same write burst.
            char slot[512];
            DWORD n = 0;
            if (ReadFile(file.get(), slot, sizeof(slot), &n, nullptr)) {
                total += n;
                std::string_view prefix(slot, n);
                auto end = prefix.find('\n');
                si::json::Doc doc;
                if (end != prefix.npos && doc.Parse(prefix.substr(0, end)) && doc.Root()["type"].Str() == "title")
                    Omp(state, messages, doc.Root(), 0);
            }
        }
        auto& v = state.view;
        constexpr uint64_t head = 64 * 1024, tail = 384 * 1024, limit = 2 * 1024 * 1024;
        std::string buf(size_t(std::min<uint64_t>(st.size - offset, head)), '\0');
        auto read = [&](uint64_t to, auto emit) {
            while (offset < to && !(stop && stop->load())) {
                OVERLAPPED where{};
                where.Offset = DWORD(offset);
                where.OffsetHigh = DWORD(offset >> 32);
                DWORD n = 0, want = DWORD(std::min<uint64_t>(buf.size(), to - offset));
                if (!ReadFile(file.get(), buf.data(), want, &n, &where) || !n) break;
                total += n;
                offset += n;
                pending.Feed(std::string_view(buf.data(), n), emit);
                if (state.skip) {
                    offset = st.size;
                    break;
                }
            }
        };
        if (!offset) {
            born = si::store::FileTimeMs(st.created);
            if (format == &kRollout && path.size() >= 42) {
                auto id = path.substr(path.size() - 42, 36);
                if (id[8] == '-' && id[13] == '-' && id[18] == '-' && id[23] == '-') v.id = si::lotmap::Narrow(id);
            }
            if (st.size > head + tail) {
                state.cut = format == &kRollout;
                read(head, [&](std::string_view line) { Line(line, now); });
                if (state.skip) return true;
                if (offset < head) {
                    *this = Record{format};
                    return true;
                }
                pending = {};
                pending.discard = true;
                // Neither an opening nor the state of a turn can be inferred across a gap.
                if (format != &kRollout) {
                    messages.Reset(state);
                    state.cut = messages.spoken = true;
                    messages.pendingName.clear();
                    v.map.turnStartedAt.reset();
                    v.map.turnEndedAt.reset();
                }
                offset = st.size - tail;
            }
        }
        read(std::min(st.size, offset + limit), [&](std::string_view line) { Line(line, now); });
        dirty = offset < st.size;
        return true;
    }
};

// omp does not always persist the invocation mode. Read only the command switches of candidate omp
// processes, and never retain the command line. A PID is not used to open or control a session.
inline bool PrintMode(std::wstring_view args) {
    size_t i = 0;
    while (i < args.size()) {
        i = args.find_first_not_of(L" \t", i);
        if (i == args.npos) break;
        size_t j = i;
        bool quoted = false;
        for (; j < args.size(); j++) {
            if (args[j] == L'"') quoted = !quoted;
            if (!quoted && (args[j] == L' ' || args[j] == L'\t')) break;
        }
        auto word = args.substr(i, j - i);
        if (word == L"--") break;
        if (word == L"-p" || word == L"--print" || word == L"--mode=print") return true;
        i = j;
    }
    return false;
}

inline bool Printing(HANDLE process) {
    struct Text {
        USHORT length, capacity;
        wchar_t* data;
    };
    using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (!query) return false;
    std::vector<uintptr_t> buf(8192 + 4);
    const ULONG size = ULONG(buf.size() * sizeof(uintptr_t));
    ULONG used = 0;
    constexpr int commandLine = 60;
    if (query(process, commandLine, buf.data(), size, &used) < 0 || used < sizeof(Text) || used > size) return false;
    auto* line = reinterpret_cast<Text*>(buf.data());
    auto start = uintptr_t(line->data) - uintptr_t(buf.data());
    if (start > used || line->length > used - start || start % alignof(wchar_t)) return false;
    return PrintMode({line->data, line->length / sizeof(wchar_t)});
}

struct Process {
    const Format* format;
    Ms start;
    bool print;
};

inline std::vector<Process> Running() {
    std::vector<Process> result;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (h == INVALID_HANDLE_VALUE) return result;
    std::unique_ptr<void, decltype(&CloseHandle)> list(h, CloseHandle);
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(h, &pe); ok; ok = Process32NextW(h, &pe)) {
        for (const Format* fmt : {&kRollout, &kMessages}) {
            if (_wcsicmp(fmt->exe, pe.szExeFile) != 0) continue;
            std::unique_ptr<void, decltype(&CloseHandle)> proc(
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID), CloseHandle);
            FILETIME start{}, exit{}, kernel{}, user{};
            if (proc && GetProcessTimes(proc.get(), &start, &exit, &kernel, &user))
                result.push_back({fmt, si::store::FileTimeMs(start), fmt == &kMessages && Printing(proc.get())});
        }
    }
    return result;
}

inline bool Live(Record& r, Ms now, const std::vector<Process>& processes) {
    auto& s = r.state;
    auto& v = s.view;
    if (!s.meta || s.skip || v.id.empty() || !v.map.turnStartedAt || r.headless || r.messages.retired) return false;
    // npm pi (including RPC) runs in node. A node process neither identifies a session nor proves it ended.
    bool running = r.format == &kPi;
    Ms nearest = 120000;
    for (auto p : processes) {
        if (p.format != r.format || p.start > v.lastActivity + 2000) continue;
        if (!p.print) running = true;
        Ms distance = std::abs(r.born - p.start);
        if (distance < nearest) {
            nearest = distance;
            r.headless = p.print;
        }
    }
    if (r.headless) return false;
    if (!s.Active()) {
        if (!r.messages.continuation.empty() && *v.map.turnEndedAt < s.created) return false;
        return now - *v.map.turnEndedAt <= kKeepDone;
    }
    if (r.messages.retrying && now - v.lastActivity >= kRetryQuiet) return false;
    return now - v.lastActivity <= (running ? kQuiet : kOrphan);
}

class Store {
    // A quiet transcript needs its stamp, not a session, board and parser. Check it again on a
    // directory notification or the next full scan, never on every tick of another session.
    struct File {
        const Format* format;
        si::store::FileStat cold;
        std::unique_ptr<Record> record;
        bool queued = false;
        bool found = false;
    };
    std::map<std::wstring, File> records_;
    using Entry = decltype(records_)::iterator;
    std::vector<Entry> awake_;
    std::map<std::wstring, std::unique_ptr<si::store::Watcher>> watches_;
    bool watchingAll_ = false;
    const std::atomic<bool>* stop_;
    std::vector<Process> processes_;
    Ms checked_ = 0;
    bool Cancelled() const { return stop_ && stop_->load(); }

    void Wake(Entry it) {
        auto& file = it->second;
        if (file.record) file.record->dirty = true;
        if (!std::exchange(file.queued, true)) awake_.push_back(it);
    }

    void Scan(const std::wstring& dir, const Format& fmt, int depth) {
        Each(dir, L"*", [&](const WIN32_FIND_DATAW& fd) {
            if (Cancelled()) return false;
            std::wstring_view name(fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (depth < fmt.levels && (&fmt != &kRollout || (name.size() == (depth ? 2 : 4) &&
                                                                 name.find_first_not_of(L"0123456789") == name.npos)))
                    Scan(dir + L"\\" + fd.cFileName, fmt, depth + 1);
            } else if (SessionFile(name, fmt)) {
                auto key = PathKey(dir + L"\\" + fd.cFileName);
                auto& file = records_.try_emplace(std::move(key), &fmt).first->second;
                if (!file.found && file.format != &fmt) file = File{&fmt};
                file.found = true;
            }
            return true;
        });
    }

public:
    explicit Store(const std::atomic<bool>* stop = nullptr) : stop_(stop) {}
    uint64_t bytes = 0;

    void Discover(const Roots& roots, bool watch) {
        for (auto& [path, file] : records_) file.found = false;
        for (auto& [dir, fmt] : roots) {
            if (Cancelled()) return;
            if (watch && !watches_.count(dir)) {
                auto w = std::make_unique<si::store::Watcher>();
                if (w->Open(dir)) watches_[dir] = std::move(w);
            }
            Scan(dir, *fmt, 0);
        }
        std::erase_if(watches_, [&](auto& kv) { return !roots.count(kv.first); });
        watchingAll_ = watch && watches_.size() == roots.size();
        awake_.clear();
        std::erase_if(records_, [](auto& kv) { return !kv.second.found; });
        for (auto it = records_.begin(); it != records_.end(); ++it) {
            it->second.queued = false;
            if (it->second.record) it->second.record->superseded = false;
            Wake(it);
        }
    }

    bool Changes() {
        bool rescan = false;
        for (auto& [dir, w] : watches_) {
            if (WaitForSingleObject(w->event(), 0) != WAIT_OBJECT_0) continue;
            auto result = w->Collect([&](std::wstring_view name) {
                if (!JsonLines(name)) return;
                auto it = records_.find(PathKey(dir + L"\\" + std::wstring(name)));
                if (it != records_.end())
                    Wake(it);
                else
                    rescan = true;
            });
            if (result != si::store::Watcher::Got::Names) rescan = true;
        }
        std::erase_if(watches_, [](auto& kv) { return !kv.second->IsOpen(); });
        return rescan;
    }

    // pi closes the file after each append. While its watches are healthy, a quiet pi session
    // (including a lingering finished card) needs neither frequent stats nor process checks.
    bool Wait(HANDLE quit, ULONGLONG scan, bool idle) const {
        bool poll = std::any_of(awake_.begin(), awake_.end(), [&](Entry it) {
            const auto& f = it->second;
            return !watchingAll_ || f.format != &kPi || !f.record || f.record->dirty;
        });
        if (poll || watches_.size() >= MAXIMUM_WAIT_OBJECTS)
            return WaitForSingleObject(quit, idle ? 700 : 250) == WAIT_TIMEOUT;
        HANDLE waits[MAXIMUM_WAIT_OBJECTS] = {quit};
        DWORD count = 1;
        for (auto& [dir, watch] : watches_) waits[count++] = watch->event();
        auto now = GetTickCount64();
        DWORD result = WaitForMultipleObjects(count, waits, FALSE, scan > now ? DWORD(scan - now) : 0);
        if (result == WAIT_FAILED) return WaitForSingleObject(quit, 700) == WAIT_TIMEOUT;
        return result != WAIT_OBJECT_0;
    }

    si::Snapshot Poll(Ms now, bool checkProcesses = true) {
        si::Snapshot out;
        out.now = now;
        std::map<std::pair<std::string_view, std::string_view>, Record*> latest;
        bool needProcesses = false, active = false;
        for (auto it : awake_) {
            if (Cancelled()) break;
            auto& [path, file] = *it;
            if (!file.record) {
                if (file.cold.size) {
                    si::store::FileStat st;
                    if (si::store::StatFile(path, st) && st == file.cold) {
                        file.queued = false;
                        continue;
                    }
                    file.cold = {};
                }
                file.record = std::make_unique<Record>(file.format);
            }
            auto& r = *file.record;
            try {
                auto& s = r.state;
                const bool wasActive = s.Active();
                // Size can advance before a directory watcher reports a resumed session.
                if (!r.dirty &&
                    (!s.view.map.turnStartedAt || now - s.view.lastActivity > (wasActive ? kQuiet : kKeepDone))) {
                    // Keep an unfinished line and its decoder, but wait for the file to change.
                    if (!Live(r, now, processes_)) file.queued = false;
                    continue;
                }
                if (!r.Read(path, now, bytes, stop_)) {
                    r = Record{r.format};
                    file.queued = false;
                    continue;
                }
                if (r.cold) {
                    file.cold = r.stamp;
                    file.record.reset();
                    file.queued = false;
                    continue;
                }
                if (r.format != &kPi && s.view.map.turnStartedAt && now - s.view.lastActivity <= kQuiet) {
                    active = true;
                    if (!wasActive && s.Active()) needProcesses = true;
                }
            } catch (...) {
                r = Record{r.format};
            }
        }
        std::erase_if(awake_, [](Entry it) { return !it->second.queued; });
        if (checkProcesses && active && (needProcesses || !checked_ || now - checked_ > 15000)) {
            processes_ = Running();
            checked_ = now;
        }
        for (auto it : awake_) {
            if (Cancelled()) break;
            auto& r = *it->second.record;
            auto& v = r.state.view;
            if (!r.state.meta || r.state.skip || r.superseded) continue;
            if (r.format == &kRollout && !Live(r, now, processes_)) continue;
            auto& best = latest[{v.company, v.id}];
            if (!best) {
                best = &r;
            } else if (r.format == &kRollout) {
                if (best->state.view.lastActivity < v.lastActivity) best = &r;
            } else {
                // The newest file wins even after its card expires: an open copy must not reappear.
                int newer = CompareFileTime(&r.stamp.written, &best->stamp.written);
                if (newer > 0 || (newer == 0 && v.lastActivity > best->state.view.lastActivity)) {
                    best->superseded = true;
                    best = &r;
                } else {
                    r.superseded = true;
                }
            }
        }
        // omp can continue an interrupted write in another file under a different id. Only the
        // exact turn it took over belongs there, never the next turn in the original file.
        for (auto& [id, r] : latest) {
            auto& from = r->messages.continuation;
            auto start = r->state.view.map.turnStartedAt;
            if (from.empty() || !start || from == id.second) continue;
            auto old = latest.find({id.first, from});
            if (old != latest.end() && old->second->state.view.map.turnStartedAt == start)
                old->second->messages.retired = true;
        }
        // Bound the UI's family walk even if a tool writes a tree of synthetic sessions at once.
        std::vector<const si::SessionView*> selected;
        for (auto& [id, r] : latest)
            if (r->format == &kRollout || Live(*r, now, processes_)) selected.push_back(&r->state.view);
        constexpr size_t most = 32;
        if (selected.size() > most) {
            std::partial_sort(selected.begin(), selected.begin() + most, selected.end(), [](auto a, auto b) {
                if (a->map.turnEndedAt.has_value() != b->map.turnEndedAt.has_value()) return !a->map.turnEndedAt;
                return a->lastActivity > b->lastActivity;
            });
            selected.resize(most);
        }
        for (auto v : selected) out.sessions.push_back(*v);
        return out;
    }
};

inline bool Same(const si::Snapshot& a, const si::Snapshot& b) {
    if (a.sessions.size() != b.sessions.size()) return false;
    for (size_t i = 0; i < a.sessions.size(); i++) {
        auto& x = a.sessions[i];
        auto& y = b.sessions[i];
        if (x.company != y.company || x.effort != y.effort || x.failed != y.failed ||
            x.contextTokens != y.contextTokens || !si::board::SameView(x, y))
            return false;
        for (size_t j = 0; j < x.map.entries.size(); ++j)
            if (x.map.entries[j].tool != y.map.entries[j].tool) return false;
    }
    return true;
}

class Reader {
    std::atomic<bool> stop_{false};
    std::thread worker_;
    HANDLE quit_ = nullptr;

public:
    ~Reader() { Stop(); }
    void Stop() {
        stop_ = true;
        if (quit_) SetEvent(quit_);
        if (worker_.joinable()) worker_.join();
        if (quit_) CloseHandle(quit_);
        quit_ = nullptr;
    }

    bool Start(si::Reader::Callback post) {
        quit_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!quit_) return false;
        try {
            worker_ = std::thread([this, post = std::move(post)]() noexcept {
                while (!stop_) {
                    try {
                        Store store(&stop_);
                        std::shared_ptr<const si::Snapshot> last;
                        auto scan = GetTickCount64();
                        while (!stop_) {
                            if (store.Changes() || GetTickCount64() >= scan) {
                                store.Discover(Homes(), true);
                                scan = GetTickCount64() + 30000;
                            }
                            auto next = store.Poll(si::store::WallMs());
                            if (!stop_ && (!last || !Same(*last, next))) {
                                last = std::make_shared<si::Snapshot>(std::move(next));
                                post(last);
                            }
                            if (!store.Wait(quit_, scan, last && last->sessions.empty())) return;
                        }
                    } catch (...) {
                        if (WaitForSingleObject(quit_, 3000) != WAIT_TIMEOUT) return;
                    }
                }
            });
        } catch (...) {
            Stop();
            return false;
        }
        return true;
    }
};

}  // namespace rc::records
