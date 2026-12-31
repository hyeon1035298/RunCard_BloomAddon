// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "rc_session.h"

namespace rc::records {

// A long running turn may start before the bounded tail. The first 48 bits of a v7 turn id
// give the time it was made, even when the only remaining records are tools and token counts.
inline Ms TurnTime(std::string_view id, Ms fallback) {
    if (id.size() != 36 || id[14] != '7') return fallback;
    Ms t = 0;
    for (char c : id.substr(0, 13)) {
        if (c == '-') continue;
        if (c >= '0' && c <= '9')
            t = 16 * t + c - '0';
        else if (c >= 'a' && c <= 'f')
            t = 16 * t + c - 'a' + 10;
        else
            return fallback;
    }
    return t > 0 && t <= fallback ? t : fallback;
}

inline void CodexItem(Session& s, Val item, Ms start, Ms end) {
    const auto type = item["type"].Str();
    const auto id = item["id"].Str();
    if (type == "AgentMessage" && item["questions"].First().Exists()) {
        s.asyncQuestion = item["delivery"].Str() == "async";
        s.view.status = si::SessionState::Ask;
        return;
    }
    std::string name;
    std::wstring label;
    if (type == "CommandExecution")
        name = "Bash";
    else if (type == "FileChange") {
        name = "Edit";
        size_t n = 0;
        for (auto file = item["changes"].First(); file.Exists() && ++n <= 512; file = file.Next()) {
            auto path = file.Key().empty() ? file["path"].Str() : file.Key();
            s.Changed(Widen(path));
            label = si::board::LastSegment(path);
        }
    } else if (type == "McpToolCall") {
        name = "mcp__" + Short(item["server"].Str()) + "__" + Short(item["tool"].Str());
    } else if (type == "ImageView") {
        name = "Read";
        label = si::board::LastSegment(item["path"].Str());
    } else if (type == "WebSearch")
        name = "WebSearch";
    else
        return;
    // A single exec wrapper may emit several native items. Replace its placeholder, not a parallel call.
    auto& es = s.view.map.entries;
    auto it = std::find_if(es.rbegin(), es.rend(),
                           [&](const si::Entry& e) { return !id.empty() && !e.endedAt && e.id == id; });
    if (it == es.rend())
        it = std::find_if(es.rbegin(), es.rend(), [&](const si::Entry& e) {
            return !e.endedAt && e.id == s.wrapper && !s.wrapper.empty() && e.startedAt <= end;
        });
    if (it != es.rend()) {
        it->tool = name;
        if (!label.empty()) it->label = Clean(label);
        it->endedAt = std::max(it->startedAt, end);
        it->status =
            item["status"].Str() == "failed" || item["exit_code"].Num() != 0 ? si::Status::Err : si::Status::Ok;
        return;
    }
    auto key = id.empty() ? std::string_view("item") : id;
    s.Call(key, name, std::min(start, end), label);
    s.Finish(key, end, item["status"].Str() == "failed" || item["exit_code"].Num() != 0);
}

inline void Codex(Session& s, Val line, Ms at) {
    auto p = line["payload"];
    if (!p.IsObject()) return;
    auto kind = line["type"].Str(), type = p["type"].Str();
    auto& v = s.view;
    if (kind == "session_meta") {
        if (s.meta) return;  // a fork may contain a copy of its predecessor's header
        s.Identity(p, si::board::ParseTime(p["timestamp"].Str()).value_or(at));
        v.provider = Short(p["model_provider"].Str());
        auto origin = p["originator"].Str();
        s.skip |= origin == "codex_exec" || origin == "codex-exec" || origin == "codex exec";
        for (auto src : {p["source"], p["thread_source"]}) {
            auto sub = src["subagent"];
            if (!sub.Exists()) sub = src["sub_agent"];
            s.skip |= src.Str() == "exec" || src.Str() == "subagent" || src.Str() == "sub_agent" || sub.Exists();
            if (sub.Exists()) v.parent = Short(sub["thread_spawn"]["parent_thread_id"].Str());
        }
        return;
    }
    if (at <= 0 || (s.created && at < s.created - 2000)) return;
    auto thread = p["thread_id"].Str();
    if (!thread.empty() && !v.id.empty() && thread != v.id) return;
    auto id = p["turn_id"].Str();
    if (kind == "event_msg" && (type == "task_started" || type == "turn_started")) {
        s.Start(Millis(p["started_at"].Num() * 1000, at), id);
        s.window = p["model_context_window"].Num();
        v.contextTokens = 0;
        v.context.reset();
        v.map.context.reset();
    }
    if (s.cut && !id.empty() && id != s.turn && (!v.map.turnStartedAt || !s.turn.empty())) {
        const Ms start = TurnTime(id, at);
        if (start >= v.map.turnStartedAt.value_or(0)) s.Start(start, id);
    }
    if (kind == "turn_context" || kind == "token_usage_record") {
        if (!p["model"].Str().empty()) v.map.model = Short(p["model"].Str());
        if (kind == "turn_context") {
            v.effort = Short(p["effort"].Str());
            s.Folder(p["cwd"].Str());
        }
        return;
    }
    if (kind == "event_msg" && type == "token_count") {
        auto info = p["info"];
        s.Usage(info["last_token_usage"]["total_tokens"].Num(), info["model_context_window"].Num());
        return;
    }
    if (!s.Active()) return;
    if (kind == "event_msg") {
        if (type == "task_complete" || type == "turn_complete" || type == "turn_aborted" || type == "turn_failed") {
            if (!id.empty() && !s.turn.empty() && id != s.turn) return;
            if (s.cut && p["started_at"].IsNumber())
                v.map.turnStartedAt = Millis(p["started_at"].Num() * 1000, *v.map.turnStartedAt);
            s.End(at, type == "turn_aborted", type == "turn_failed");
        } else if (type == "item_completed") {
            CodexItem(s, p["item"], Millis(p["started_at_ms"].Num(), at), Millis(p["completed_at_ms"].Num(), at));
        } else if (type == "exec_approval_request" || type == "apply_patch_approval_request" ||
                   type == "request_user_input" || type == "elicitation_request")
            v.status = si::SessionState::Ask;
        else if (type == "exec_command_begin" || type == "exec_command_end" || type == "user_message")
            v.status = si::SessionState::Work;
        return;
    }
    if (kind != "response_item") return;
    auto call = p["call_id"].Str();
    if (type == "function_call" || type == "custom_tool_call") {
        v.status = si::SessionState::Work;
        s.asyncQuestion = false;
        auto name = p["name"].Str();
        auto input = p["input"].Str();
        si::json::Doc args;
        if (p["arguments"].IsString()) args.Parse(p["arguments"].Str());
        bool wrapped = name == "exec";
        if (wrapped) {
            s.wrapper = Short(call);
            // The wrapper contains code, not a shell command. Only identify known tools, never show its text.
            for (auto tool : {"apply_patch", "exec_command", "update_plan", "spawn_agent", "web__run"})
                if (input.find(tool) != std::string_view::npos) {
                    name = tool;
                    break;
                }
        }
        if (name == "apply_patch") {
            auto pos = !wrapped && input.starts_with("*** Begin Patch") ? input.find(" File: ") : input.npos;
            auto path = pos == input.npos ? std::string_view() : input.substr(pos + 7);
            path = path.substr(0, path.find_first_of("\r\n"));
            if (!path.empty()) s.Changed(Widen(path));
            s.Call(call, "Edit", at, si::board::LastSegment(path));
        } else
            s.Tool(call, name, p["arguments"].IsObject() ? p["arguments"] : args.Root(), at);
    } else if (type == "function_call_output" || type == "custom_tool_call_output") {
        s.Finish(call, at, p["is_error"].IsTrue() || p["status"].Str() == "failed");
    } else if (type == "message" && p["role"].Str() == "user")
        v.status = si::SessionState::Work;
}

}  // namespace rc::records
