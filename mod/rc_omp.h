// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "rc_session.h"

#include <utility>

namespace rc::records {

inline void OmpModel(Session& s, Val model, Val provider) {
    auto id = model.IsObject() ? model["id"].Str() : model.Str();
    if (id.empty()) return;
    auto vendor = model.IsObject() ? model["provider"].Str() : provider.Str();
    if (auto slash = id.find('/'); vendor.empty() && slash != id.npos) {
        vendor = id.substr(0, slash);
        id.remove_prefix(slash + 1);
    }
    if (!vendor.empty()) s.view.provider = Short(vendor);
    s.view.map.model = Short(id);
    if (model["contextWindow"].IsNumber()) s.window = model["contextWindow"].Num();
}

// T3 can name a pi session after its opening, before or after that message. The comparison
// stays in the reader, never in a view. A missing opening cannot establish that a name is safe.
struct MessageState {
    bool spoken = false, titleSlot = false, forked = false, retrying = false, retired = false;
    std::string continuation;
    std::optional<std::string> failed;
    std::set<std::string> approvals;
    std::wstring opening, pendingName;

    void Name(si::SessionView& v, std::wstring title) {
        v.title.clear();
        if (!spoken) {
            pendingName = Clean(title);
            return;
        }
        if (opening.empty()) return;
        auto clean = Clean(title);
        if (clean.starts_with(L"[")) {
            auto end = clean.find(L']');
            if (end >= 2 && end <= 49 && end + 1 < clean.size()) clean = Clean(clean.substr(end + 1));
        }
        if (clean.empty() || clean.ends_with(L"...") || clean.ends_with(L"\x2026")) return;
        auto lower = si::lotmap::Lower(clean);
        if (lower.find(opening) != lower.npos) return;
        int words = 0, copied = 0;
        for (size_t start = 0; start < lower.size();) {
            auto end = lower.find(L' ', start);
            auto word = std::wstring_view(lower).substr(start, end - start);
            ++words;
            if (opening.find(word) != opening.npos) ++copied;
            if (end == lower.npos) break;
            start = end + 1;
        }
        if (copied * 2 < words) v.title = std::move(clean);
    }

    void Opening(si::SessionView& v, Val content) {
        spoken = true;
        if (content.IsArray()) {
            for (auto part = content.First(); part.Exists(); part = part.Next())
                if (part["text"].IsString()) {
                    content = part["text"];
                    break;
                }
        }
        constexpr size_t most = 4096;
        if (content.IsString() && content.Str().size() < si::json::kMaxString)
            opening = si::lotmap::Lower(Clean(Widen(content.Str()).substr(0, most), most));
        Name(v, std::exchange(pendingName, {}));
    }

    void Reset(Session& s) {
        retrying = s.cut = false;
        failed.reset();
        approvals.clear();
    }

    void Resume(Session& s) {
        failed.reset();
        s.view.map.turnEndedAt.reset();
        s.view.failed = false;
        s.view.status = si::SessionState::Work;
    }

    void Answered(Session& s, std::string_view id) {
        auto key = Short(id);
        std::erase_if(approvals, [&](const auto& call) { return call == key; });
        if (!approvals.empty()) {
            s.view.status = si::SessionState::Approval;
            return;
        }
        auto& entries = s.view.map.entries;
        bool asking = std::any_of(entries.begin(), entries.end(),
                                  [](const auto& e) { return !e.endedAt && e.tool == "AskUserQuestion"; });
        s.view.status = asking ? si::SessionState::Ask : si::SessionState::Work;
    }
};

// pi and omp share the session header and the message/tool wire format. The header id, not
// the timestamped filename, entry id or parentSession (the path a fork came from), identifies a run.
inline void Omp(Session& s, MessageState& state, Val line, Ms at) {
    auto type = line["type"].Str();
    auto& v = s.view;
    if (type == "title") {
        state.titleSlot = true;
        state.Name(v, line["source"].Str() == "user" ? Widen(line["title"].Str()) : L"");
        return;
    }
    if (type == "session") {
        auto id = line["id"].Str();
        constexpr auto letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-";
        if (id.empty() || id.size() > 256 || id.find_first_not_of(letters) != id.npos || (s.meta && v.id != id)) {
            s.skip = true;
            return;
        }
        s.Identity(line, at);
        v.parent = Short(line["parentSessionId"].Str());
        s.skip |= line["parentSessionId"].IsString() || line["source"].Str() == "subagent";
        state.continuation = Short(line["continuationOf"].Str());
        state.forked = line["parentSession"].IsString() && state.continuation.empty();
        if (!state.titleSlot && line["titleSource"].Str() == "user") state.Name(v, Widen(line["title"].Str()));
        return;
    }
    s.skip |= !s.meta || type == "session_init";
    if (s.skip) return;
    if (type == "session_info" && v.company == "pi") state.Name(v, Widen(line["name"].Str()));
    auto m = line["message"];
    auto role = m["role"].Str();
    bool own = m["synthetic"].IsTrue() || m["attribution"].Str() == "agent";
    if (type == "message" && role == "user" && !own && !state.spoken) state.Opening(v, m["content"]);
    if (at <= 0 || (state.forked && at < s.created)) return;
    auto seen = [&] { v.lastActivity = std::max(v.lastActivity, at); };
    if (type == "session_end" || type == "session_close" || type == "session_shutdown") {
        state.Reset(s);
        s.End(at, true, false);
    } else if (type == "context_edit" && state.failed && line["replacement"].IsNull() && line["targetId"].IsString() &&
               line["targetId"].Str() == *state.failed) {
        state.Resume(s);
        state.retrying = true;
        seen();
    } else if (type == "custom" && v.company == "omp") {
        auto event = line["customType"].Str();
        auto call = line["data"]["toolCallId"].Str();
        if (event == "session_exit" || event == "session_activation") {
            // Reopening a long-idle file is not a fresh stop to show. A real completion still lingers.
            if (s.Active() || state.failed) state.retired = true;
            state.Reset(s);
            s.End(at, true, false);
        } else if (s.Active() && event == "tool_approval_requested") {
            if (state.approvals.size() < si::board::kKeep) state.approvals.insert(Short(call));
            v.status = si::SessionState::Approval;
            seen();
        } else if (s.Active() && event == "tool_approval_resolved") {
            state.Answered(s, call);
            seen();
        }
    } else if (type == "model_change") {
        OmpModel(s, line["model"].Exists() ? line["model"] : line["modelId"], line["provider"]);
        if (line["contextWindow"].IsNumber()) s.window = line["contextWindow"].Num();
    } else if (type == "thinking_level_change")
        v.effort = Short(line["thinkingLevel"].Str());
    else if (type == "message") {
        if (role == "user") {
            s.skip |= Headless(m) || m["attribution"].Str() == "subagent";
            s.cut = false;
            if (s.skip || (own && (!s.Active() || state.retired))) return;
            state.Reset(s);
            state.retired = false;
            s.Start(at);
            seen();
            return;
        }
        if (role != "assistant" && role != "toolResult") return;
        if (s.cut) s.Start(at);
        if (state.failed) state.Resume(s);
        if (!s.Active()) return;
        s.cut = state.retrying = false;
        seen();
        if (role == "toolResult") {
            s.Finish(m["toolCallId"].Str(), at, m["isError"].IsTrue());
            state.Answered(s, m["toolCallId"].Str());
            return;
        }
        OmpModel(s, m["model"], m["provider"]);
        auto usage = m["usage"], context = m["contextSnapshot"];
        double used = context["promptTokens"].Num();
        if (!used) used = usage["input"].Num() + usage["cacheRead"].Num() + usage["cacheWrite"].Num();
        if (!used) used = usage["totalTokens"].Num();
        s.Usage(used, context["contextWindow"].Num());
        auto reason = m["stopReason"].Str();
        bool tool = false;
        for (auto part = m["content"].First(); part.Exists(); part = part.Next()) {
            if (part["type"].Str() != "toolCall") continue;
            s.Tool(part["id"].Str(), part["name"].Str(), part["arguments"], at);
            tool = true;
        }
        if (reason == "aborted" || reason == "cancelled") {
            state.Reset(s);
            s.End(at, true, false);
        } else if (reason == "error" || reason == "failed" || (!tool && reason == "length")) {
            state.Reset(s);
            s.End(at, false, true);
            state.failed = Short(line["id"].Str());
        } else if (!tool && (reason == "stop" || reason == "endTurn")) {
            state.Reset(s);
            s.End(at, false, false);
        }
    }
}

}  // namespace rc::records
