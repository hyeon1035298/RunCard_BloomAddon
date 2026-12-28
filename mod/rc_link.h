// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: the line to Bloom. Bloom serves a named pipe (Bloom.run-card.<session>.<user SID>, this Windows user's
// only); the card holds one connection to it on a thread of its own, tries again every few seconds while Bloom is
// not there, and makes sure the other end is this user's Bloom.exe in this Windows session: the pipe's owner is this
// user (a pipe someone else made first under the same name is not), and its server runs in this session. Bloom passes
// on the permission requests and questions Claude Code asks through Bloom's hook, and takes the answers back; the card
// also asks Bloom to open a session. One UTF-8 JSON object per line (the protocol: Bloom's
// src/Bloom/App/RunCardProtocol.cs).
//
// The thread hands each line to the window as a message: (msg, kLine, new std::string) — the window deletes it —
// and (msg, kUp, 0) / (msg, kDown, 0) when the line comes up or goes. Sending is the window's, at any time.
//
// What the thread works with (Line) is shared by it and the Link, and goes with the last of them: a thread held up in a
// call to the system may end after the Link and the window are gone.

#pragma once

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

#include <atomic>
#include <cwctype>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace rc {

class Link {
public:
    enum : WPARAM { kLine = 0, kUp = 1, kDown = 2 };

    ~Link() { Stop(); }

    // The pipe's name: RUN_CARD_PIPE when set (the test program), else Bloom's.
    static std::wstring PipeName() {
        wchar_t env[256];
        DWORD n = GetEnvironmentVariableW(L"RUN_CARD_PIPE", env, ARRAYSIZE(env));
        if (n && n < ARRAYSIZE(env)) return L"\\\\.\\pipe\\" + std::wstring(env, n);
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        std::wstring sid;
        HANDLE token = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
            DWORD size = 0;
            GetTokenInformation(token, TokenUser, nullptr, 0, &size);
            std::string buffer(size, '\0');
            LPWSTR text = nullptr;
            if (size && GetTokenInformation(token, TokenUser, buffer.data(), size, &size) &&
                ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text)) {
                sid = text;
                LocalFree(text);
            }
            CloseHandle(token);
        }
        return L"\\\\.\\pipe\\Bloom.run-card." + std::to_wstring(session) + L"." + sid;
    }

    bool Start(HWND to, UINT msg) {
        auto line = std::make_shared<Line>();
        line->to = to;
        line->msg = msg;
        line->name = PipeName();
        line->test = GetEnvironmentVariableW(L"RUN_CARD_PIPE", nullptr, 0) > 0;
        line->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!line->stop) return false;
        auto share = std::make_unique<std::shared_ptr<Line>>(line);
        thread_ = CreateThread(nullptr, 0, &Link::Main, share.get(), 0, nullptr);
        if (!thread_) return false;
        share.release();  // the thread's (Main)
        line_ = std::move(line);
        return true;
    }

    // Ends the line: nothing more is posted to the window. False when the thread did not end in kStopMs: it ends on its
    // own later, and the DLL with its code has to stay until then.
    bool Stop() {
        if (!thread_) return true;
        line_->to = nullptr;
        SetEvent(line_->stop);
        bool ended = WaitForSingleObject(thread_, kStopMs) == WAIT_OBJECT_0;
        CloseHandle(thread_);
        thread_ = nullptr;
        return ended;
    }

    bool Up() const { return line_ && line_->up; }
    DWORD BloomPid() const { return line_ ? line_->bloomPid.load() : 0; }

    // Sends one line (a newline is added); false when there is no line to Bloom, a write on it failed already (it is
    // ending), or the write did not go through.
    // On explorer's UI thread: waits at most kWriteMs (Bloom reads all the time, so a write normally goes at once).
    bool Send(const std::string& text) {
        if (!line_) return false;
        std::lock_guard<std::mutex> hold(line_->write);
        HANDLE pipe = line_->pipe.load();
        if (!pipe || line_->broken) return false;
        std::string out = text + "\n";
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ov.hEvent) return false;
        DWORD wrote = 0;
        bool started = WriteFile(pipe, out.data(), DWORD(out.size()), nullptr, &ov) || GetLastError() == ERROR_IO_PENDING;
        if (started && WaitForSingleObject(ov.hEvent, kWriteMs) != WAIT_OBJECT_0) CancelIoEx(pipe, &ov);
        // Waits for the write, or its cancelling, to finish either way: the system writes into `ov` until then.
        bool ok = started && GetOverlappedResult(pipe, &ov, &wrote, TRUE) && wrote == out.size();
        CloseHandle(ov.hEvent);
        if (!ok) {
            // Part of a line may have gone, and would run into the next: this connection ends (the thread connects
            // again).
            line_->broken = true;
            CancelIoEx(pipe, nullptr);
        }
        return ok;
    }

private:
    static constexpr DWORD kRetryMs = 2000;
    static constexpr DWORD kWriteMs = 500;
    static constexpr DWORD kStopMs = 3000;
    static constexpr size_t kMaxLine = 1 << 20;  // a request is a few KB; anything this long is not one

    // A piece of this process's token (TokenUser, TokenOwner) in a buffer of its own; empty when it can't be read.
    static std::vector<uint64_t> TokenPart(TOKEN_INFORMATION_CLASS what) {
        std::vector<uint64_t> out;
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return out;
        DWORD size = 0;
        GetTokenInformation(token, what, nullptr, 0, &size);
        out.resize((size + 7) / 8);
        if (!size || !GetTokenInformation(token, what, out.data(), size, &size)) out.clear();
        CloseHandle(token);
        return out;
    }

    // The pipe was made by this user: a pipe of the same name that another user made first would hand its requests
    // to, and take answers from, whoever made it. Bloom's pipe is owned by its token's owner: the user, or the
    // Administrators group for a full administrator token (explorer and Bloom then share it).
    static bool OwnedByMe(HANDLE pipe) {
        auto user = TokenPart(TokenUser), owns = TokenPart(TokenOwner);
        if (user.empty()) return false;
        PSID owner = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (GetSecurityInfo(pipe, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &sd) !=
            ERROR_SUCCESS)
            return false;
        bool ok = owner && IsValidSid(owner) &&
                  (EqualSid(owner, reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid) ||
                   (!owns.empty() && EqualSid(owner, reinterpret_cast<TOKEN_OWNER*>(owns.data())->Owner)));
        LocalFree(sd);
        return ok;
    }

    static bool SameSession(DWORD pid) {
        DWORD mine = 0, theirs = 0;
        return ProcessIdToSessionId(GetCurrentProcessId(), &mine) && ProcessIdToSessionId(pid, &theirs) &&
               mine == theirs;
    }

    // The server is a Bloom.exe.
    static bool IsBloom(DWORD pid) {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!p) return false;
        wchar_t path[MAX_PATH];
        DWORD n = MAX_PATH;
        bool ok = QueryFullProcessImageNameW(p, 0, path, &n);
        CloseHandle(p);
        if (!ok) return false;
        const wchar_t* name = wcsrchr(path, L'\\');
        return name && _wcsicmp(name + 1, L"Bloom.exe") == 0;
    }

    // The connection and all the thread uses.
    struct Line {
        std::atomic<HWND> to{nullptr};  // null once the window's side has stopped
        UINT msg = 0;
        bool test = false;
        std::wstring name;
        HANDLE stop = nullptr;
        std::atomic<HANDLE> pipe{nullptr};
        std::atomic<bool> up{false};
        std::atomic<bool> broken{false};  // a write failed: the connection ends
        std::atomic<DWORD> bloomPid{0};
        std::mutex write;

        ~Line() {
            if (stop) CloseHandle(stop);
        }

        // The connection let go after the thread failed: no more writes to it, and the window told it is down.
        void Drop() noexcept {
            HANDLE was = nullptr;
            try {
                std::lock_guard<std::mutex> hold(write);
                was = pipe.exchange(nullptr);
            } catch (...) {
            }
            if (was) CloseHandle(was);
            if (up.exchange(false)) Post(kDown);
        }

        void Post(WPARAM what, std::string* text = nullptr) {
            HWND window = to;
            if (!window || !PostMessageW(window, msg, what, reinterpret_cast<LPARAM>(text))) delete text;
        }

        void Run() {
            while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
                HANDLE made =
                    CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
                ULONG server = 0;
                // The test program's stand-in Bloom (RUN_CARD_PIPE) is not a Bloom.exe.
                if (made != INVALID_HANDLE_VALUE && (!OwnedByMe(made) || !GetNamedPipeServerProcessId(made, &server) ||
                                                     !SameSession(server) || (!test && !IsBloom(server)))) {
                    CloseHandle(made);
                    made = INVALID_HANDLE_VALUE;
                }
                if (made == INVALID_HANDLE_VALUE) {
                    if (WaitForSingleObject(stop, kRetryMs) != WAIT_TIMEOUT) return;
                    continue;
                }
                bloomPid = server;
                broken = false;
                pipe = made;
                up = true;
                Post(kUp);
                Read(made);
                {
                    std::lock_guard<std::mutex> hold(write);
                    pipe = nullptr;
                }
                up = false;
                CloseHandle(made);
                Post(kDown);
                if (WaitForSingleObject(stop, kRetryMs) != WAIT_TIMEOUT) return;
            }
        }

        // Reads lines until the pipe breaks or the card stops.
        void Read(HANDLE from) {
            OVERLAPPED ov{};
            ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!ov.hEvent) return;
            std::string pending;
            char buffer[4096];
            while (!broken) {
                ResetEvent(ov.hEvent);
                DWORD got = 0;
                if (!ReadFile(from, buffer, sizeof(buffer), nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) break;
                HANDLE wait[2] = {stop, ov.hEvent};
                DWORD r = WaitForMultipleObjects(2, wait, FALSE, INFINITE);
                if (r != WAIT_OBJECT_0 + 1) {
                    CancelIoEx(from, &ov);
                    GetOverlappedResult(from, &ov, &got, TRUE);
                    break;
                }
                if (!GetOverlappedResult(from, &ov, &got, FALSE) || got == 0) break;
                pending.append(buffer, got);
                for (size_t nl; (nl = pending.find('\n')) != std::string::npos;) {
                    std::string text = pending.substr(0, nl);
                    pending.erase(0, nl + 1);
                    if (!text.empty() && text.back() == '\r') text.pop_back();
                    if (!text.empty()) Post(kLine, new std::string(std::move(text)));
                }
                if (pending.size() > kMaxLine) break;
            }
            CloseHandle(ov.hEvent);
        }
    };

    std::shared_ptr<Line> line_;
    HANDLE thread_ = nullptr;

    static DWORD WINAPI Main(void* share) {
        std::unique_ptr<std::shared_ptr<Line>> own(static_cast<std::shared_ptr<Line>*>(share));
        Line& line = **own;
        try {
            line.Run();
        } catch (...) {
            // Nothing crosses the thread's edge (explorer would end): the line ends here, as when the pipe breaks.
            line.Drop();
        }
        return 0;
    }
};

// A JSON string literal for UTF-8 text.
inline std::string JsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char u[8];
                    snprintf(u, sizeof(u), "\\u%04x", c);
                    out += u;
                } else {
                    out += char(c);
                }
        }
    }
    return out + "\"";
}

// A line that names one session: `kin` (ask Bloom for its parent and sub-sessions), `question` (the choices of the
// question it waits on), `can` (whether it takes words).
inline std::string SessionLine(const char* t, const std::string& session) {
    return std::string("{\"t\":\"") + t + "\",\"session\":" + JsonString(session) + "}";
}

// `say`: words (UTF-8) for a session, with the choices picked for the question it waits on when there is one.
inline std::string SayLine(const std::string& session,
                           const std::string& text,
                           const std::vector<std::vector<int>>* picks,
                           const std::string& requestId = {}) {
    std::string line = "{\"t\":\"say\",\"session\":" + JsonString(session) + ",\"text\":" + JsonString(text);
    if (!requestId.empty()) line += ",\"requestId\":" + JsonString(requestId);
    if (picks) {
        line += ",\"picks\":[";
        for (size_t i = 0; i < picks->size(); i++) {
            line += i ? ",[" : "[";
            for (size_t k = 0; k < (*picks)[i].size(); k++) line += (k ? "," : "") + std::to_string((*picks)[i][k]);
            line += "]";
        }
        line += "]";
    }
    return line + "}";
}

}  // namespace rc
