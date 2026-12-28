// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "si/si_board.h"

namespace rc::records {

using si::Ms;
using si::json::Val;
using si::lotmap::Clean;
using si::lotmap::Widen;

inline std::string Short(std::string_view text) {
    return std::string(text.substr(0, 256));
}

inline Ms Millis(double n, Ms fallback) {
    return n > 0 && n < 253402300800000.0 ? Ms(n) : fallback;
}

inline bool Headless(Val v) {
    auto mode = v["mode"].Str();
    return mode == "print" || mode == "one-shot" || mode == "oneshot" || mode == "exec" || v["print"].IsTrue() ||
           v["headless"].IsTrue() || v["oneShot"].IsTrue();
}

// Both wire formats fill the same view the cards take from the board reader. Only short labels
// and identifiers survive a line. No prompt, command argument or output becomes a step label.
struct Session {
    si::SessionView view;
    bool skip = false, meta = false, cut = false, asyncQuestion = false;
    double window = 0;
    std::set<std::wstring> files;
    std::string turn, wrapper;
    Ms created = 0;

    void Folder(std::string_view cwd) {
        if (cwd.empty()) return;
        auto path = Widen(cwd);
        std::replace(path.begin(), path.end(), L'/', L'\\');
        CharLowerBuffW(path.data(), DWORD(path.size()));
        path += L'\\';
        if (path.find(L"\\bloom\\ai\\") != std::wstring::npos || path.find(L"\\local\\ai\\") != std::wstring::npos)
            skip = true;
        view.project = Clean(si::board::LastSegment(cwd));
    }

    void Identity(Val p, Ms time) {
        meta = true;
        created = time;
        if (view.id.empty()) view.id = Short(p["id"].Str());
        Folder(p["cwd"].Str());
        skip |= Headless(p) || p["isSubagent"].IsTrue() || p["subagent"].IsTrue();
    }

    bool Active() const { return view.map.turnStartedAt && !view.map.turnEndedAt; }

    void Start(Ms time, std::string_view id = {}) {
        auto& b = view.map;
        turn = Short(id);
        wrapper.clear();
        b.turnStartedAt = time;
        b.turnEndedAt.reset();
        b.turnAborted = view.failed = asyncQuestion = false;
        b.entries.clear();
        b.filesChanged = 0;
        files.clear();
        view.status = si::SessionState::Work;
    }

    void End(Ms time, bool aborted, bool failed) {
        if (!Active()) return;
        auto& b = view.map;
        b.turnEndedAt = std::max(time, *b.turnStartedAt);
        b.turnAborted = aborted;
        view.failed = failed;
        view.status = si::SessionState::Idle;
        for (auto& e : b.entries)
            if (!e.endedAt) {
                e.status = aborted ? si::Status::Block : failed ? si::Status::Err : si::Status::Ok;
                e.endedAt = std::max(time, e.startedAt);
            }
    }

    void Usage(double used, double limit) {
        if (limit > 0 && limit < 1e12) window = limit;
        if (used > 0 && used < 1e12) view.contextTokens = int64_t(used);
        if (used > 0 && used < 1e12 && window > 0)
            view.context = view.map.context = std::min(100.0, std::round(1000.0 * used / window) / 10.0);
    }

    void Changed(std::wstring path) {
        if (!path.empty() && files.size() < 512) files.insert(path.substr(0, 512));
        view.map.filesChanged = int(files.size());
    }

    void Call(std::string_view id, std::string_view name, Ms at, std::wstring label = {}) {
        if (!Active() || name.empty()) return;
        auto& es = view.map.entries;
        if (es.size() >= si::board::kKeep) es.erase(es.begin());
        auto& e = es.emplace_back();
        e.id = Short(id);
        e.startedAt = std::max(at, *view.map.turnStartedAt);
        e.tool = Short(name);
        e.label = Clean(label);
        if (name == "AskUserQuestion") view.status = si::SessionState::Ask;
    }

    void Finish(std::string_view id, Ms at, bool failed) {
        auto& es = view.map.entries;
        if (id.empty()) return;
        for (auto i = es.rbegin(); i != es.rend(); ++i) {
            if (i->id != id || i->endedAt) continue;
            i->endedAt = std::max(at, i->startedAt);
            i->status = failed ? si::Status::Err : si::Status::Ok;
            if (i->tool == "AskUserQuestion" && !asyncQuestion) view.status = si::SessionState::Work;
            break;
        }
    }

    void Tool(std::string_view id, std::string_view name, Val args, Ms at) {
        auto path = args["path"].Str();
        if (path.empty()) path = args["file_path"].Str();
        auto label = Clean(si::board::LastSegment(path));
        if (name == "read" || name == "read_file")
            Call(id, "Read", at, label);
        else if (name == "edit" || name == "write" || name == "apply_patch" || name == "patch") {
            Changed(Widen(path));
            Call(id, "Edit", at, label);
        } else if (name == "bash" || name == "shell" || name == "exec_command" || name == "shell_command" ||
                   name == "write_stdin" || name == "powershell" || name == "python")
            Call(id, "Bash", at, Widen(args["description"].Str()));
        else if (name == "grep" || name == "find" || name == "ls" || name == "search" || name == "tool_search")
            Call(id, "Grep", at);
        else if (name == "update_plan" || name == "todo_write" || name == "todo")
            Call(id, "TodoWrite", at);
        else if (name == "web_search" || name == "web" || name == "web__run")
            Call(id, "WebSearch", at);
        else if (name == "task" || name == "spawn_agent" || name == "send_message" || name == "wait_agent")
            Call(id, "Agent", at, Widen(args["task_name"].Str()));
        else if (name == "ask" || name == "ask_user" || name == "request_user_input" ||
                 name == "request_user_input_async")
            Call(id, "AskUserQuestion", at);
        else
            Call(id, name, at);
    }
};

}  // namespace rc::records
