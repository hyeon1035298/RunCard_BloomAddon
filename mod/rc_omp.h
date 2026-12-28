// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "rc_session.h"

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

inline void Omp(Session& s, Val line, Ms at) {
    auto type = line["type"].Str();
    auto& v = s.view;
    if (type == "title") {
        v.title = Clean(Widen(line["title"].Str()));
        return;
    }
    if (type == "session") {
        s.Identity(line, at);
        v.parent = Short(line["parentSessionId"].Str());
        s.skip |= !v.parent.empty() || line["source"].Str() == "subagent";
        return;
    }
    if (at <= 0) return;
    if (type == "model_change") {
        OmpModel(s, line["model"].Exists() ? line["model"] : line["modelId"], line["provider"]);
        if (line["contextWindow"].IsNumber()) s.window = line["contextWindow"].Num();
    } else if (type == "thinking_level_change")
        v.effort = Short(line["thinkingLevel"].Str());
    else if (type == "message") {
        auto m = line["message"];
        auto role = m["role"].Str();
        if (role == "user") {
            s.skip |= Headless(m) || m["attribution"].Str() == "subagent";
            s.Start(at);
            return;
        }
        if (s.cut && !v.map.turnStartedAt && (role == "assistant" || role == "toolResult")) s.Start(at);
        if (!s.Active()) return;
        if (role == "toolResult") {
            s.Finish(m["toolCallId"].Str(), at, m["isError"].IsTrue());
            return;
        }
        if (role != "assistant") return;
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
        if (reason == "aborted" || reason == "cancelled")
            s.End(at, true, false);
        else if (reason == "error" || reason == "failed" || reason == "length")
            s.End(at, false, true);
        else if (!tool && (reason == "stop" || reason == "endTurn"))
            s.End(at, false, false);
    }
}

}  // namespace rc::records
