// SPDX-License-Identifier: GPL-3.0-only
//
// Run card test program: draws cards outside explorer, into a PNG, from invented sessions (no transcript is read).
// It shows each state the card has, dark and light, at twice the size, so the picture can be checked against the
// design it follows; and it checks a few facts about the steps and the picture (exit code 1 when one fails).
//
//   card-host.exe <out.png> [--ko|--en] [--look default|glass] [--accent RRGGBB] [--accent-dark RRGGBB]
//                 [--solid] [--see N] [--cards N] [--scale N] [--width N] [--gauge line|ruler]
//   --look draws the cards in that theme of Bloom's (default), and checks them there (the colours and the click places
//   are checked in every theme each time); --accent sets the accent of both themes, --accent-dark after it the dark
//   theme's alone; --solid draws them as with Bloom's glass off, --see at that
//   유리 투명도 (30) and --cards with that 카드 투명도 (none chosen); --scale is the picture's size in percent (200);
//   --width draws the cards that wide (DIPs), as a small monitor may have them; --gauge draws the steps' gauge in
//   that shape of Bloom's (line).

#include "../mod/rc_draw.h"
#include "../mod/rc_link.h"
#include "../mod/rc_place.h"
#include "../mod/rc_records.h"
#include "../mod/si/si_board.h"
#include "bloom_accent.h"

#include <d2d1_1.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
using rc::Ms;

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_failed++;
}

constexpr Ms kT0 = 1795400000000;  // the invented turn's start

si::Entry E(const char* tool, const wchar_t* label, double start, double end, si::Status status = si::Status::Ok) {
    si::Entry e;
    e.tool = tool;
    e.label = label;
    e.station = si::Station::Files;
    e.startedAt = kT0 + Ms(start * 1000);
    if (end >= 0) e.endedAt = kT0 + Ms(end * 1000);
    e.status = end >= 0 ? status : si::Status::Run;
    return e;
}

si::SessionView Session(bool done) {
    si::SessionView v;
    v.id = "fixture";
    v.title = L"billing";
    v.status = done ? si::SessionState::Idle : si::SessionState::Work;
    v.map.model = "claude-sonnet-5-5";
    v.map.turnStartedAt = kT0;
    auto& es = v.map.entries;
    si::Entry you;  // the turn's own first entry: not a tool, not a step
    you.station = si::Station::You;
    you.startedAt = kT0;
    es.push_back(you);
    const wchar_t* reads[] = {L"billing/invoice.ts", L"billing/plan.ts", L"billing/tax.ts", L"lib/money.ts"};
    for (int i = 0; i < 4; i++) es.push_back(E("Read", reads[i], 0.1 + i * 0.1, 1.9));
    for (int i = 0; i < 4; i++) es.push_back(E("Grep", L"Grep", 2.0 + i * 0.2, 3.4));
    es.push_back(E("Edit", L"billing/invoice.ts", 3.5, 6.0));
    const wchar_t* tests[] = {L"tests/invoice.test.ts", L"tests/plan.test.ts", L"tests/tax.test.ts"};
    for (int i = 0; i < 3; i++) es.push_back(E("Edit", tests[i], 6.1 + i * 0.3, 7.9));
    if (done) {
        es.push_back(E("Bash", L"Run unit tests", 8.0, 11.3));
        es.push_back(E("Bash", L"Push fix/proration-rounding", 11.5, 12.9));
        v.map.turnEndedAt = kT0 + 13200;
        v.map.filesChanged = 4;
    } else {
        es.push_back(E("Bash", L"Run unit tests", 8.0, -1));
    }
    return v;
}

void Fixtures(bool ko) {
    rc::Card work = rc::CardOf(Session(false), ko);
    Check(work.steps.size() == 4, "work: runs of one kind folded into four steps");
    Check(work.phase == rc::Phase::Work, "work: phase");
    Check(rc::Current(work) && rc::Current(work)->icon == rc::Icon::Shell, "work: the running step is the shell");
    Check(work.model == L"Claude Sonnet 5.5", "model name");
    rc::Card done = rc::CardOf(Session(true), ko);
    Check(done.phase == rc::Phase::Done && !rc::Current(done), "done: phase, nothing running");
    Check(rc::Covers(work, nullptr, work.id, "start", kT0, false), "a working pill shows its own start");
    Check(!rc::Covers(work, nullptr, "other", "start", kT0, true), "no claim for another session");
    Check(!rc::Covers(work, nullptr, work.id, "waiting", kT0, true), "working does not show waiting");
    Check(rc::Covers(done, nullptr, done.id, "done", kT0, true), "the finished card covers its own completion");
    Check(!rc::Covers(done, nullptr, done.id, "done", kT0, false), "no claim for a folded completion");
    Check(!rc::Covers(done, nullptr, done.id, "done", *done.turnEnd + 1, true), "old completion held open");
    rc::Card waiting = work;
    waiting.phase = rc::Phase::Ask;
    Check(!rc::Covers(waiting, nullptr, work.id, "waiting", kT0, true), "a status alone cannot answer an approval");
    Check(!rc::Covers(waiting, nullptr, work.id, "question", kT0, true), "waiting without answer controls");
    waiting.phase = rc::Phase::Approve;
    waiting.canSay = true;
    rc::Ask request;
    request.from = "sub";
    request.inRow = true;
    request.questions.emplace_back();
    Check(rc::Covers(waiting, &request, "sub", "question", kT0, true), "a child's question on its parent");
    Check(!rc::Covers(waiting, &request, work.id, "question", kT0, true), "not its parent's question");
    Check(!rc::Covers(waiting, &request, "sub", "question", kT0, false), "no claim without visible choices");
    waiting.canSay = false;
    Check(!rc::Covers(waiting, &request, "sub", "waiting", kT0, true), "no claim without an active reply row");
    request.inRow = false;
    Check(rc::Covers(waiting, &request, "sub", "waiting", kT0, true), "a visible approval can answer on the card");
    Check(!rc::Covers(waiting, &request, "sub", "question", kT0, true), "a hook request is not a T3 question");
    Check(rc::ModelName("claude-haiku-4-5-20251001") == L"Claude Haiku 4.5", "model name: date left out");
    Check(rc::ModelName("claude-opus-5-5[1m]") == L"Claude Opus 5.5", "model name: [1m] left out");
    Check(rc::Clock(13200) == L"0:13" && rc::Clock(3723000) == L"1:02:03", "clock");
    Check(rc::Duration(false, 1900, false) == L"1.9s" && rc::Duration(false, 65000, false) == L"1m 5s", "durations");
}

// ---- sub-work: a main session (Opus) with a subagent (Sonnet), a T3 Claude sub-session (Sonnet) and a Codex one ----

si::Entry Sub(si::Entry e, const char* agent) {
    e.agentId = agent;
    e.from = si::From::Agents;
    return e;
}

// A subagent's model step, as the reader writes it ("sonnet 5.5 · step 1 · subagent").
si::Entry ModelStep(const char* agent, const wchar_t* label, double start) {
    si::Entry e;
    e.station = si::Station::Model;
    e.label = label;
    e.agentId = agent;
    e.from = si::From::Agents;
    e.startedAt = kT0 + Ms(start * 1000);
    e.endedAt = e.startedAt + 300;
    e.status = si::Status::Ok;
    return e;
}

si::SessionView MainSession(bool done) {
    si::SessionView v;
    v.id = "main";
    v.title = L"run-card";
    v.status = done ? si::SessionState::Idle : si::SessionState::Work;
    v.map.model = "claude-opus-5-5";
    v.map.turnStartedAt = kT0;
    auto& es = v.map.entries;
    es.push_back(E("Read", L"mod/rc_model.h", 0.1, 0.6));
    es.push_back(E("Read", L"mod/rc_draw.h", 0.2, 0.6));
    es.push_back(E("TodoWrite", L"", 0.8, 0.9));
    es.push_back(E("Agent", L"Review the diff", 1.0, done ? 2.9 : -1));
    es.push_back(ModelStep("a1", L"sonnet 5.5 \x00B7 step 1 \x00B7 subagent", 1.05));
    es.push_back(Sub(E("Read", L"mod/rc_link.h", 1.2, 1.8), "a1"));
    es.push_back(Sub(E("Read", L"tools/card-host.cpp", 1.3, 1.8), "a1"));
    es.push_back(ModelStep("a2", L"opus 5.5 \x00B7 step 1 \x00B7 subagent", 1.5));
    es.push_back(Sub(E("Grep", L"Grep", 1.6, 1.7), "a2"));
    es.push_back(Sub(E("Grep", L"Grep", 6.0, 6.4), "a1"));
    if (done) v.map.turnEndedAt = kT0 + 3000;
    return v;
}

si::SessionView ChildSession() {
    si::SessionView v;
    v.id = "child";
    v.title = L"문서 정리";
    v.status = si::SessionState::Work;
    v.map.model = "claude-sonnet-5-5";
    v.map.turnStartedAt = kT0 + 4500;
    v.map.entries.push_back(E("Bash", L"Build the add-on", 5.0, -1));
    return v;
}

constexpr const char* kKinLine =
    "{\"t\":\"kin\",\"session\":\"main\",\"parent\":null,\"kids\":["
    "{\"thread\":\"t1\",\"session\":\"child\",\"title\":\"\xEB\xAC\xB8\xEC\x84\x9C \xEC\xA0\x95\xEB\xA6\xAC\",\"company\":\"claude\","
    "\"model\":\"claude-sonnet-5-5\",\"state\":\"run\",\"start\":1795400004500,\"end\":null},"
    "{\"thread\":\"t2\",\"session\":\"\",\"title\":\"Lint cleanup\",\"company\":\"codex\",\"model\":\"gpt-6-luna\","
    "\"state\":\"run\",\"start\":1795400004000,\"end\":null}]}";

// The main card with its subs' steps taken in and numbered, as the window makes it (`subs` off: its own steps only),
// from the sessions read here: `main` and `more`.
rc::Card CardWith(const si::SessionView& main, const std::vector<const si::SessionView*>& more,
                  const std::map<std::string, rc::Kin>& kin, bool ko, bool subs = true, rc::SubNumbers* numbers = nullptr) {
    std::map<std::string, const si::SessionView*> views{{main.id, &main}};
    for (const si::SessionView* v : more) views[v->id] = v;
    rc::Card c = rc::CardOf(main, ko);
    rc::TakeIn(c, rc::ChildrenOf(main.id, kin, views), ko);
    rc::WorkOn(c);
    rc::SubNumbers fresh;
    rc::NumberSubs(c, numbers ? *numbers : fresh);
    if (!subs) rc::HideSubs(c);
    return c;
}

rc::Card MainCard(const si::SessionView& main, const si::SessionView& child, const std::map<std::string, rc::Kin>& kin, bool ko,
                  bool subs = true, rc::SubNumbers* numbers = nullptr) {
    return CardWith(main, {&child}, kin, ko, subs, numbers);
}

// A sub-session of the child (a grandchild of the main session): a Claude session read here.
si::SessionView GrandSession() {
    si::SessionView v;
    v.id = "grand";
    v.title = L"문서 정리 2";
    v.status = si::SessionState::Work;
    v.map.model = "claude-sonnet-5-5";
    v.map.turnStartedAt = kT0 + 5200;
    v.map.entries.push_back(E("Edit", L"mod/rc_model.h", 5.5, -1));
    return v;
}

const rc::Step* StepOf(const rc::Card& c, const std::string& sub) {
    for (auto& s : c.steps)
        if (s.sub && s.subOf == sub) return &s;
    return nullptr;
}

// A file of the add-on's folder (the program is build/test/card-host.exe in it), as bytes; empty when not there.
std::string AddonFile(const wchar_t* name) {
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path(exe, n);
    for (int up = 0; up < 3; up++) path.resize(path.find_last_of(L"\\/"));
    path += L"\\";
    path += name;
    std::string out;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char buf[4096];
        for (size_t got; (got = std::fread(buf, 1, sizeof buf, f)) > 0;) out.append(buf, got);
        std::fclose(f);
    }
    return out;
}

// card.subtasks's default in the settings Bloom shows (settings.schema.json); nothing when it is not there.
std::optional<bool> SubtasksDefault() {
    std::string text = AddonFile(L"settings.schema.json");
    si::json::Doc doc;
    if (!doc.Parse(text)) return std::nullopt;
    for (si::json::Val g = doc.Root()["groups"].First(); g.Exists(); g = g.Next())
        for (si::json::Val it = g["items"].First(); it.Exists(); it = it.Next())
            if (it["key"].Str() == "card.subtasks" && it["type"].Str() == "bool" && it["default"].IsBool())
                return it["default"].IsTrue();
    return std::nullopt;
}

// The reader's record of every subagent at work (Board::live), as Begin, Finish, TurnComplete and Settle keep it: past
// the 80 kept entries and the 12 the map shows, an open call's end though its row has gone, forgotten when it ends or
// is silent past kLiveMs.
void BoardLiveChecks() {
    namespace sb = si::board;
    sb::Session s;
    auto call = [&](const char* agent, Ms at, bool open) {
        si::board::Start st = sb::MakeStart(si::Station::Files, L"Read", si::From::Agents, open ? std::nullopt : std::optional(si::Status::Ok));
        st.agentId = agent;
        st.tool = "Read";
        st.startedAt = at;
        if (!open) st.endedAt = at;
        return sb::Begin(s, st, at);
    };
    std::string slow = call("slow", kT0, true);
    for (int k = 0; k < 100; k++) call(("w" + std::to_string(k % 14)).c_str(), kT0 + 1000 + k, false);
    bool trimmed = std::none_of(s.board.entries.begin(), s.board.entries.end(), [&](const si::Entry& e) { return e.id == slow; });
    Check(trimmed && s.board.agents.size() == 12 && s.board.live.size() == 15 && s.board.live["slow"].calls.size() == 1,
          "board live: a slow agent's open call kept past the 80 entries, all 15 agents past the 12 shown");
    sb::Finish(s, slow, si::Status::Ok, kT0 + 5000);
    Check(s.board.live["slow"].calls.empty() && s.board.live["slow"].last == kT0 + 5000,
          "board live: its call's end counts though its row has gone");
    sb::TurnComplete(s, std::string("slow"), false, kT0 + 6000);
    sb::Settle(s, "w0", si::Status::Ok, kT0 + 6000);  // w0 is past the 12 the map shows
    Check(!s.board.live.count("slow") && !s.board.live.count("w0") && s.board.live.count("w1"),
          "board live: an agent that ends (its turn, or a background one's notice past the 12) is forgotten");
    call("late", kT0 + 6000 + sb::kLiveMs + 2000, false);
    Check(s.board.live.size() == 1 && s.board.live.count("late"), "board live: agents silent past kLiveMs are forgotten");

    // A background command stays open past its call's answer; a TaskStop's answer ends it (no notification follows).
    {
        sb::Session t;
        auto doc = [](const char* text) {
            auto d = std::make_unique<si::json::Doc>();
            d->Parse(text);
            return d;
        };
        auto run = doc(R"({"id":"tu1","name":"Bash","input":{"command":"sleep 300","run_in_background":true}})");
        sb::ToolCall(t, run->Root()["id"], run->Root()["name"], run->Root()["input"], std::nullopt, kT0);
        auto ran = doc(R"({"tool_use_id":"tu1"})");
        auto ranLine = doc(R"({"toolUseResult":{"backgroundTaskId":"bg1"}})");
        sb::ToolResult(t, ran->Root(), ranLine->Root(), kT0 + 100);
        auto open = [&] {
            return std::any_of(t.board.entries.begin(), t.board.entries.end(),
                               [](const si::Entry& e) { return e.task == "bg1" && e.status == si::Status::Run; });
        };
        bool runs = open();
        auto stop = doc(R"({"id":"tu2","name":"TaskStop","input":{"task_id":"bg1"}})");
        sb::ToolCall(t, stop->Root()["id"], stop->Root()["name"], stop->Root()["input"], std::nullopt, kT0 + 5000);
        auto stopped = doc(R"({"tool_use_id":"tu2"})");
        auto stoppedLine = doc(R"({"toolUseResult":{"message":"stopped"}})");
        sb::ToolResult(t, stopped->Root(), stoppedLine->Root(), kT0 + 5100);
        Check(runs && !open(),
              "board tasks: a background command runs on past its answer, a TaskStop's answer ends it");
    }

    // The turn ends, a background command's notification comes, Claude calls a tool on it and answers: from the
    // notification to that answer the card works again, its turn still from the first prompt.
    {
        sb::Session t = sb::CreateSession("bg");
        auto apply = [&](const char* text) {
            si::json::Doc d;
            d.Parse(text);
            sb::ApplyLine(t, d.Root(), std::nullopt);
            sb::EndChunk(t, std::nullopt);
        };
        auto card = [&](Ms now) { return rc::CardOf(sb::ViewOf(t), false, now); };
        Ms asked = sb::ParseTime("2026-11-23T10:00:00.000Z").value_or(0);
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:00:00.000Z","message":{"role":"user","content":"Build it"}})");
        apply(
            R"({"type":"assistant","timestamp":"2026-11-23T10:00:01.000Z","requestId":"r1","message":{"model":"claude-opus-5-5","content":[{"type":"tool_use","id":"tu1","name":"Bash","input":{"command":"make","run_in_background":true}}],"stop_reason":"tool_use"}})");
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:00:02.000Z","message":{"role":"user","content":[{"type":"tool_result","tool_use_id":"tu1","content":"started"}]},"toolUseResult":{"backgroundTaskId":"bg1"}})");
        apply(
            R"({"type":"assistant","timestamp":"2026-11-23T10:00:03.000Z","requestId":"r2","message":{"model":"claude-opus-5-5","content":[{"type":"text","text":"Building."}],"stop_reason":"end_turn"}})");
        bool ended = t.board.turnEndedAt == asked + 3000;
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:01:30.000Z","origin":{"kind":"task-notification"},"message":{"role":"user","content":"<task-notification>\n<task-id>bg1</task-id>\n<status>completed</status>\n</task-notification>"}})");
        rc::Card told = card(asked + 91000);
        apply(
            R"({"type":"assistant","timestamp":"2026-11-23T10:01:31.000Z","requestId":"r3","message":{"model":"claude-opus-5-5","content":[{"type":"tool_use","id":"tu2","name":"Read","input":{"file_path":"build.log"}}],"stop_reason":"tool_use"}})");
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:01:32.000Z","message":{"role":"user","content":[{"type":"tool_result","tool_use_id":"tu2","content":"ok"}]}})");
        rc::Card reading = card(asked + 92000);
        apply(
            R"({"type":"assistant","timestamp":"2026-11-23T10:01:35.000Z","requestId":"r4","message":{"model":"claude-opus-5-5","content":[{"type":"text","text":"Built."}],"stop_reason":"end_turn"}})");
        rc::Card done = card(asked + 96000);
        Check(ended && told.phase == rc::Phase::Work && told.tasksRunning == 0 && !told.turnEnd &&
                  told.turnStart == asked && rc::Lingers(told, asked + 91000 + 60000, 20000) &&
                  reading.phase == rc::Phase::Work && done.phase == rc::Phase::Done && done.turnStart == asked &&
                  done.turnEnd == asked + 95000 && done.steps.size() == 2,
              "board tasks: a notification after the turn works again until the next answer, from the first prompt");
    }

    // The same notification recorded only in the transcript gets no model turn: the card stays done from the earlier
    // end and goes when the finished card's time is up.
    {
        sb::Session t = sb::CreateSession("bg");
        auto apply = [&](const char* text) {
            si::json::Doc d;
            d.Parse(text);
            sb::ApplyLine(t, d.Root(), std::nullopt);
            sb::EndChunk(t, std::nullopt);
        };
        auto card = [&](Ms now) {
            rc::Card c = rc::CardOf(sb::ViewOf(t), false, now);
            rc::WorkOn(c);
            return c;
        };
        Ms asked = sb::ParseTime("2026-11-23T10:00:00.000Z").value_or(0);
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:00:00.000Z","message":{"role":"user","content":"Build it"}})");
        apply(
            R"({"type":"assistant","timestamp":"2026-11-23T10:00:01.000Z","requestId":"r1","message":{"model":"claude-opus-5-5","content":[{"type":"tool_use","id":"tu1","name":"Bash","input":{"command":"make","run_in_background":true}}],"stop_reason":"tool_use"}})");
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:00:02.000Z","message":{"role":"user","content":[{"type":"tool_result","tool_use_id":"tu1","content":"started"}]},"toolUseResult":{"backgroundTaskId":"bg1"}})");
        apply(
            R"({"type":"assistant","timestamp":"2026-11-23T10:00:03.000Z","requestId":"r2","message":{"model":"claude-opus-5-5","content":[{"type":"text","text":"Building."}],"stop_reason":"end_turn"}})");
        apply(
            R"({"type":"user","timestamp":"2026-11-23T10:00:10.000Z","origin":{"kind":"task-notification"},"queueTranscriptOnly":true,"message":{"role":"user","content":"<task-notification>\n<task-id>bg1</task-id>\n<status>completed</status>\n</task-notification>"}})");
        rc::Card told = card(asked + 10000);
        rc::Card later = card(asked + 24000);
        Check(told.phase == rc::Phase::Done && told.tasksRunning == 0 && told.turnEnd == asked + 3000 &&
                  told.turnStart == asked && rc::Lingers(told, asked + 10000, 20000) &&
                  later.phase == rc::Phase::Done && !rc::Lingers(later, asked + 24000, 20000),
              "board tasks: a notification only recorded in the transcript leaves the turn done, gone after its time");
    }

    // A command's call and answer read seconds late: the map replays them when read (0.8 s at most); a view for a
    // caller that draws no map keeps their own times (3.2 s) and makes no rows.
    {
        sb::Session r;
        sb::SetArrival(r, kT0 + 5000);
        si::board::Start st = sb::MakeStart(si::Station::Shell, L"make");
        st.tool = "Bash";
        std::string id = sb::Begin(r, st, kT0);
        sb::Finish(r, id, si::Status::Ok, kT0 + 3200);
        si::SessionView shown = sb::ViewOf(r), read = sb::ViewOf(r, false);
        const si::Entry &m = shown.map.entries.back(), &b = read.map.entries.back();
        Check(m.startedAt == kT0 + 5000 && m.endedAt == kT0 + 5000 + sb::kReplayMaxMs && !shown.rows.empty() &&
                  b.startedAt == kT0 && b.endedAt == kT0 + 3200 && read.rows.empty() && read.nowLeft.empty(),
              "board view: lines read late are replayed for the map; with no map drawn they keep their own times");
    }

    // A question the session waits on stays among the kept entries however much work comes after it.
    sb::Session q;
    si::board::Start ask = sb::MakeStart(si::Station::You, L"Question", si::From::Core);
    ask.tool = "AskUserQuestion";
    ask.startedAt = kT0;
    std::string asked = sb::Begin(q, ask, kT0);
    for (int k = 0; k < 120; k++) {
        si::board::Start st = sb::MakeStart(si::Station::Files, L"Read", si::From::Agents, si::Status::Ok);
        st.agentId = "busy";
        st.tool = "Read";
        sb::Begin(q, st, kT0 + 10 + k);
    }
    bool kept = std::any_of(q.board.entries.begin(), q.board.entries.end(),
                            [&](const si::Entry& e) { return e.id == asked && e.status == si::Status::Run; });
    Check(kept && q.board.entries.size() == 81, "board: an open question is kept past the 80 entries (the card keeps it)");
}

void KinChecks(bool ko) {
    // Bloom's line read.
    auto good = rc::ParseKin(kKinLine);
    Check(good && good->session == "main" && good->parent.empty() && good->kids.size() == 2 &&
              good->kids[0].session == "child" && good->kids[0].title == L"문서 정리" && good->kids[0].company == "claude" &&
              good->kids[0].start == kT0 + 4500 && !good->kids[0].end && good->kids[1].session.empty() &&
              good->kids[1].company == "codex" && good->kids[1].Working(),
          "kin: a good line, its parent and two kids");
    auto bare = rc::ParseKin("{\"t\":\"kin\",\"session\":\"s1\"}");
    auto sparse = rc::ParseKin("{\"t\":\"kin\",\"session\":\"s1\",\"parent\":\"p1\",\"kids\":[{\"state\":\"ask\"},{\"title\":\"x\"},7]}");
    Check(bare && bare->parent.empty() && bare->kids.empty() && sparse && sparse->parent == "p1" && sparse->kids.size() == 1 &&
              sparse->kids[0].company == "other" && sparse->kids[0].state == rc::KidState::Ask && sparse->kids[0].title.empty(),
          "kin: missing fields read as none (a kid with no state left out)");
    auto wrong = rc::ParseKin("{\"t\":\"kin\",\"session\":\"s1\",\"parent\":5,\"kids\":\"no\"}");
    Check(!rc::ParseKin("{\"t\":\"kin\",") && !rc::ParseKin("{\"t\":\"kin\"}") && !rc::ParseKin("{\"t\":\"can\",\"session\":\"s1\"}") &&
              wrong && wrong->parent.empty() && wrong->kids.empty(),
          "kin: a malformed line is none; malformed parts are no parent, no kids");

    // Other companies' model names (for their cards).
    Check(rc::OtherModelName(L"gpt-6-luna") == L"GPT-6 Luna" && rc::OtherModelName(L"gpt-6.1-sol") == L"GPT-6.1 Sol" &&
              rc::OtherModelName(L"gpt-5.4-mini") == L"GPT-5.4 Mini" && rc::OtherModelName(L"gemini-4-neon") == L"Gemini 4 Neon" &&
              rc::OtherModelName(L"gpt-5") == L"GPT-5",
          "other model: GPT and Gemini ids read as names");
    Check(rc::OtherModelName(L"llama-3.3-70b") == L"llama-3.3-70b" && rc::OtherModelName(L"gpt-oss") == L"gpt-oss" &&
              rc::OtherModelName(L"gpt") == L"gpt" && rc::OtherModelName(L"gemini-4-Neon") == L"gemini-4-Neon" &&
              rc::OtherModelName(L"gpt-.5-x") == L"gpt-.5-x" && rc::OtherModelName(L"gpt-6--x") == L"gpt-6--x",
          "other model: unknown ids stay as given");

    // The steps merged in the order they began, the subs' marked.
    std::map<std::string, rc::Kin> kin{{"main", *good}};
    si::SessionView main = MainSession(false), child = ChildSession();
    rc::Card c = MainCard(main, child, kin, ko);
    bool ordered = true;
    for (size_t i = 1; i < c.steps.size(); i++) ordered = ordered && c.steps[i - 1].startedAt <= c.steps[i].startedAt;
    auto find = [&](Ms start) -> const rc::Step* {
        for (auto& s : c.steps)
            if (s.startedAt == kT0 + start) return &s;
        return nullptr;
    };
    const rc::Step *reads = find(100), *agent = find(1000), *a1 = find(1200), *a2 = find(1600), *codex = find(4000),
                   *kid = find(5000), *late = find(6000);
    Check(c.steps.size() == 8 && ordered && reads && !reads->sub && agent && !agent->sub && a1 && a1->sub &&
              a1->subOf == "agent:a1" && a2 && a2->sub && late && late->sub && late->subOf == "agent:a1" && kid && kid->sub &&
              kid->subOf == "session:child" && codex && codex->sub && codex->subOf == "thread:t2" && !codex->endedAt,
          "merge: main, subagent and sub-session steps in the order they began, the subs' marked");
    Check(codex && codex->running == rc::Tr(ko, L"Codex 하위, Lint cleanup", L"Codex subtask, Lint cleanup"),
          "merge: a Codex sub-session is one running step naming it");
    Check(c.model == L"Claude Opus 5.5" && c.kidsRunning == 2, "merge: the model line stays the main model; two subs at work");
    Check(rc::Under(c) == kid, "merge: the headline names the newest step under way (the sub-session's)");

    // The subs numbered [S1], [S2]... in the order they first appear on the card, each keeping its number.
    {
        auto no = [](const rc::Card& card, Ms start) {
            for (auto& s : card.steps)
                if (s.startedAt == kT0 + start) return s.subNo;
            return -1;
        };
        // At first only the Codex sub-session is listed: the subagents and it.
        rc::Kin codexOnly = *good;
        codexOnly.kids.erase(codexOnly.kids.begin());
        std::map<std::string, rc::Kin> early{{"main", codexOnly}};
        rc::SubNumbers n;
        rc::Card c1 = MainCard(main, child, early, ko, true, &n);
        Check(no(c1, 100) == 0 && no(c1, 1000) == 0 && no(c1, 1200) == 1 && no(c1, 1600) == 2 && no(c1, 4000) == 3 &&
                  no(c1, 6000) == 1,
              "sub tags: S1, S2... in the order the subs first appear; a sub's later step keeps its number");
        // Then the Claude sub-session comes, started before the Codex one: it gets the next number, the others keep theirs.
        si::SessionView earlyKid = ChildSession();
        earlyKid.map.turnStartedAt = kT0 + 1000;
        earlyKid.map.entries[0].startedAt = kT0 + 1100;
        std::map<std::string, rc::Kin> full{{"main", *good}};
        rc::Card c2 = MainCard(main, earlyKid, full, ko, true, &n);
        Check(no(c2, 1100) == 4 && no(c2, 1200) == 1 && no(c2, 1600) == 2 && no(c2, 4000) == 3 && no(c2, 6000) == 1,
              "sub tags: a sub that comes later gets the next number though it started earlier; no number moves");
        // The Codex sub-session done (its line gone): the others keep their numbers.
        rc::Kin noCodex = *good;
        noCodex.kids.pop_back();
        std::map<std::string, rc::Kin> gone{{"main", noCodex}};
        rc::Card c3 = MainCard(main, earlyKid, gone, ko, true, &n);
        Check(no(c3, 1100) == 4 && no(c3, 1600) == 2 && no(c3, 4000) == -1, "sub tags: a sub gone leaves the others' numbers");
        // A fresh count: the full card in first-appearance order; a new turn starts from S1 again.
        rc::SubNumbers m;
        rc::Card c4 = MainCard(main, child, full, ko, true, &m);
        Check(no(c4, 1200) == 1 && no(c4, 1600) == 2 && no(c4, 4000) == 3 && no(c4, 5000) == 4,
              "sub tags: all at once, by their first step's start");
        si::SessionView next = MainSession(false);
        next.map.turnStartedAt = kT0 + 10;
        for (auto& e : next.map.entries) e.startedAt += 10;
        next.map.entries.erase(next.map.entries.begin() + 4, next.map.entries.begin() + 7);  // a1's first steps gone
        rc::Card c5 = MainCard(next, child, full, ko, true, &n);
        Check(no(c5, 1610) == 1 && no(c5, 4000) == 2 && no(c5, 5000) == 3 && no(c5, 6010) == 4,
              "sub tags: a new turn numbers from S1 again");
        bool named = false;
        for (const rc::Card* card : {&c1, &c2, &c4})
            for (auto& s : card->steps)
                for (const wchar_t* w : {L"Sonnet", L"Opus", L"GPT", L"Luna", L"sonnet", L"gpt"})
                    named = named || (s.sub && (s.done.find(w) != std::wstring::npos || s.running.find(w) != std::wstring::npos));
        Check(!named, "sub tags: no sub step carries a model name");
    }

    // card.subtasks off: the main session's steps only, the subs still counted.
    {
        rc::Card off = MainCard(main, child, kin, ko, false);
        bool none = !off.steps.empty() && std::none_of(off.steps.begin(), off.steps.end(), [](const rc::Step& s) { return s.sub; });
        const rc::Step* under = rc::Under(off);
        Check(none && off.steps.size() == 3 && off.kidsRunning == 2 && under && !under->sub && under->startedAt == kT0 + 1000,
              "subs off: no sub step (nor the Codex line), the subs at work counted, the headline names the main step");
        rc::Card offDone = MainCard(MainSession(true), child, kin, ko, false);
        Check(offDone.kidsRunning == 2 && rc::Lingers(offDone, kT0 + 3000 + 600000, 20000) &&
                  std::none_of(offDone.steps.begin(), offDone.steps.end(), [](const rc::Step& s) { return s.sub; }),
              "subs off: a done card still stays while its subs work");
    }
    Check(SubtasksDefault() == std::optional<bool>(false), "subs: card.subtasks is in the settings, off by default");
    {
        std::string wh = AddonFile(L"mod\\run-card.wh.cpp");
        // (No line end in what is looked for: a checkout may have either kind.)
        Check(wh.find("  - subtasks: false") != std::string::npos && wh.find("bool subtasks = false;") != std::string::npos,
              "subs: the add-on's own default is off too");
    }

    // A sub-session gets no card while its parent is read here.
    std::set<std::string> both{"main", "child"}, alone{"child"};
    std::map<std::string, rc::Kin> own{{"child", rc::Kin{"child", "main", {}}}};
    Check(rc::ParentOf("child", kin, both) == "main" && rc::ParentOf("child", own, both) == "main" &&
              rc::ParentOf("main", kin, both).empty() && rc::ParentOf("child", kin, alone).empty() &&
              rc::CardFor("child", kin, both) == "main" && rc::CardFor("main", kin, both) == "main",
          "kin: a sub-session's work goes on its parent's card (its own when the parent is not read here)");
    // Its own answer names the parent though the parent's list has it no more (done): its steps stay on the card.
    std::map<std::string, rc::Kin> after{{"main", rc::Kin{"main", "", {}}}, {"child", rc::Kin{"child", "main", {}}}};
    rc::Card later = MainCard(main, child, after, ko);
    Check(later.steps.size() == 7 && later.kidsRunning == 0 && StepOf(later, "session:child"),
          "kin: a finished kid's own answer keeps its steps on the card (not at work: no list has it)");

    // The parent's card stays while a kid works, past its turn.
    si::SessionView over = MainSession(true);
    rc::Card ended = MainCard(over, child, kin, ko);
    Ms lateNow = kT0 + 3000 + 600000;
    Check(ended.phase == rc::Phase::Work && rc::Lingers(ended, lateNow, 20000),
          "linger: a turn over while its kids work is not done: the card works on");
    rc::Card quiet = rc::CardOf(over, ko);
    Check(!rc::Lingers(quiet, lateNow, 20000) && rc::Lingers(quiet, kT0 + 3000 + 5000, 20000) &&
              rc::Lingers(quiet, lateNow, 20000, lateNow - 1000),
          "linger: with no kid at work it goes doneSeconds after the turn (or after its kids were last seen)");
    // Written while the PC's clock ran 9 hours fast, read once Windows set it back: the turn is over, the card goes.
    Ms quietEnd = quiet.turnEnd.value_or(0);
    Check(quiet.turnEnd && !rc::Lingers(quiet, quietEnd - 9 * 3600000, 20000) &&
              rc::Lingers(quiet, quietEnd - 5000, 20000),
          "linger: an end hours past now (a clock set back) is over; one a few seconds past now still lingers");

    // Its own subagents (a background agent, a workflow's) at work past the turn: the card works on, no Stop; one quiet
    // too long (killed: no end) does not keep it; once they end it says how long it all took. The board's record of
    // live agents (Board::live) is what counts: not the 80 kept entries nor the 12 the map shows.
    {
        si::SessionView v = MainSession(true);
        v.map.live["a1"] = {kT0 + 7000, {"e-open"}};  // in a tool call since 7 s
        Ms at = kT0 + 8000;
        rc::Card a = CardWith(v, {}, {}, ko);
        rc::Card w = rc::CardOf(v, ko, at);
        rc::WorkOn(w);
        w.stoppable = true;
        Check(a.agentsRunning == 1 && w.agentsRunning == 1 && w.phase == rc::Phase::Work && rc::Lingers(w, lateNow, 20000) &&
                  rc::Painter::ButtonsOf(w, nullptr) == 0,
              "subagents: at work past the turn, the card works on with no Stop (the turn is over)");
        rc::Card stale = rc::CardOf(v, ko, kT0 + 7000 + rc::kAgentCallMs);
        rc::WorkOn(stale);
        v.map.live["a1"] = {kT0 + 6400, {}};  // idle, its last line in this turn
        rc::Card idle = rc::CardOf(v, ko, kT0 + 6400 + rc::kAgentQuietMs);
        rc::Card fresh = rc::CardOf(v, ko, kT0 + 6400 + rc::kAgentQuietMs - 1000);
        Check(stale.agentsRunning == 0 && stale.phase == rc::Phase::Done && idle.agentsRunning == 0 && fresh.agentsRunning == 1,
              "subagents: one quiet too long is not at work (an open call 30 min, else 10)");
        // From the last turn: idle, it is not this turn's; in a long call that began before this turn, it is.
        v.map.live["a1"] = {kT0 - 60000, {}};
        rc::Card before = rc::CardOf(v, ko, at);
        v.map.live["a1"] = {kT0 - 60000, {"e-build"}};
        rc::Card building = rc::CardOf(v, ko, at);
        // Past the 12 the map shows, and with none of its rows kept: still counted.
        v.map.live.clear();
        for (int k = 0; k < 20; k++) v.map.live["w" + std::to_string(k)] = {kT0 + 7000, {}};
        rc::Card many = rc::CardOf(v, ko, at);
        Check(before.agentsRunning == 0 && building.agentsRunning == 1 && many.agentsRunning == 20 && v.map.agents.empty(),
              "subagents: a long call from the last turn counts, an idle one does not; twenty at once all count");
        rc::Card over2 = rc::CardOf(MainSession(true), ko);
        rc::WorkOn(over2);
        Check(over2.agentsRunning == 0 && over2.phase == rc::Phase::Done && over2.subsEnd == kT0 + 6400,
              "subagents: all ended, done; the time it took runs to its subs' last step");
    }
    // A background command (a Bash or Monitor call run on) at work past the turn: the card works on, its headline the
    // command's, with no Stop. One begun before this Claude Code started, or older than the longest one may run, does
    // not keep it; nor does a stopped turn's.
    {
        si::SessionView v = MainSession(true);
        si::Entry bg = E("Bash", L"Wait for the build", 2.5, -1);
        bg.task = "bg1";
        v.map.entries.push_back(bg);
        Ms at = kT0 + 8000;
        rc::Card w = rc::CardOf(v, ko, at);
        rc::WorkOn(w);
        w.stoppable = true;
        const rc::Step* under = rc::Under(w);
        Check(w.tasksRunning == 1 && w.agentsRunning == 0 && w.phase == rc::Phase::Work && rc::WorksOn(w) &&
                  rc::Lingers(w, lateNow, 20000) && under && under->icon == rc::Icon::Shell &&
                  rc::Painter::ButtonsOf(w, nullptr) == 0,
              "background: a command run on past the turn keeps the card working, named in its headline, no Stop");
        rc::Card old = rc::CardOf(v, ko, at, kT0 + 3000);
        rc::Card stale = rc::CardOf(v, ko, kT0 + 2500 + rc::kTaskMaxMs);
        rc::WorkOn(old);
        rc::WorkOn(stale);
        v.map.turnAborted = true;
        rc::Card aborted = rc::CardOf(v, ko, at);
        rc::WorkOn(aborted);
        Check(
            old.tasksRunning == 0 && old.phase == rc::Phase::Done && stale.tasksRunning == 0 &&
                aborted.phase == rc::Phase::Stopped && !rc::WorksOn(aborted) && !rc::Lingers(aborted, lateNow, 20000),
            "background: one from before this Claude Code, one past the longest run, or a stopped turn's: no work on");
    }
    // A subagent's request under the main session's id.
    si::SessionView asking = MainSession(false);
    asking.map.entries.push_back(Sub(E("Bash", L"Run the tests", 6.5, -1), "a1"));
    auto who = rc::SubagentAsking(asking.map, L"Bash", ko);
    asking.map.entries.push_back(E("Bash", L"git status", 6.6, -1));
    Check(who && *who == rc::Tr(ko, L"하위 에이전트, Review the diff", L"Subagent, Review the diff") &&
              rc::SubagentAsking(asking.map, L"Bash", ko) == std::wstring() &&
              !rc::SubagentAsking(asking.map, L"Edit", ko),
          "subagent ask: told from the board (a subagent's, the main loop's, not there yet)");

    // The line to Bloom: an answer to the sub-session's question goes to that session.
    std::vector<std::vector<int>> picks{{1}};
    Check(rc::SayLine("child", "ok", &picks) == "{\"t\":\"say\",\"session\":\"child\",\"text\":\"ok\",\"picks\":[[1]]}" &&
              rc::SessionLine("kin", "main") == "{\"t\":\"kin\",\"session\":\"main\"}",
          "lines: say with picks to the sub-session, kin");
    Check(rc::SayLine("child", "typed", nullptr, "req1") ==
              R"({"t":"say","session":"child","text":"typed","requestId":"req1"})",
          "the request id follows a typed answer without picks");
}

// A sub at work only while Bloom says so, its subs' subs on the card, a sub's number kept across its two names, a
// waiting Codex sub shown with card.subtasks off, the words' target kept.
void LineageChecks(bool ko) {
    auto good = rc::ParseKin(kKinLine);
    si::SessionView main = MainSession(false), over = MainSession(true), child = ChildSession(), grand = GrandSession();
    Ms late = kT0 + 3000 + 600000;

    // A sub-session is at work only while Bloom lists it as running or asking: one killed (its transcript's turn left
    // open) or stopped does not keep the card up.
    {
        std::map<std::string, rc::Kin> gone{{"main", rc::Kin{"main", "", {}}}, {"child", rc::Kin{"child", "main", {}}}};
        rc::Card c = MainCard(over, child, gone, ko);
        const rc::Step* kid = StepOf(c, "session:child");
        Check(c.kidsRunning == 0 && kid && !kid->endedAt && !rc::Lingers(c, late, 20000),
              "kin: a sub no list has is not at work though its turn stays open (killed); the card goes after doneSeconds");
        rc::Kin ended = *good;
        ended.kids[0].state = rc::KidState::Stopped;
        ended.kids[1].state = rc::KidState::Done;
        rc::Card s = MainCard(over, child, {{"main", ended}}, ko);
        Check(s.kidsRunning == 0 && !StepOf(s, "thread:t2") && StepOf(s, "session:child") && !rc::Lingers(s, late, 20000),
              "kin: a sub Bloom says is stopped or done is not at work (a Codex one leaves no line)");
        // Claude Code's own subagents (the same transcript) are not subs counted at work: the turn keeps the card.
        rc::Card a = MainCard(main, child, {}, ko);
        Check(a.kidsRunning == 0 && StepOf(a, "agent:a1") && StepOf(a, "agent:a2") && !StepOf(a, "session:child") &&
                  rc::Lingers(a, late, 20000),
              "kin: subagents' steps as before, never counted as sub-sessions at work");
    }

    // A sub's sub (and its Codex or Gemini sub) goes on the main card with its own number, its question too.
    {
        rc::Kin childKin{"child", "main", {}};
        rc::Kid g;
        g.thread = "t3";
        g.session = "grand";
        g.title = L"문서 정리 2";
        g.company = "claude";
        g.start = kT0 + 5200;
        rc::Kid gem;
        gem.thread = "t4";
        gem.title = L"Gemini side";
        gem.company = "gemini";
        gem.state = rc::KidState::Ask;
        gem.start = kT0 + 5300;
        childKin.kids = {g, gem};
        std::map<std::string, rc::Kin> kin{{"main", *good}, {"child", childKin}};
        std::set<std::string> ids{"main", "child", "grand"};
        rc::Card c = CardWith(main, {&child, &grand}, kin, ko);
        const rc::Step *kid = StepOf(c, "session:child"), *gs = StepOf(c, "session:grand"), *codex = StepOf(c, "thread:t2"),
                       *gemini = StepOf(c, "thread:t4");
        std::set<int> numbers;
        for (auto& s : c.steps)
            if (s.sub) numbers.insert(s.subNo);
        Check(rc::CardFor("grand", kin, ids) == "main" && rc::CardFor("child", kin, ids) == "main" && kid && gs && codex &&
                  gemini && gemini->asks && c.kidsRunning == 4 && gs->subNo > 0 && gs->subNo != kid->subNo &&
                  numbers.size() == 6 && !numbers.count(0),
              "kin: a sub's subs join the main card, each with its own number, all counted at work");
        std::map<std::string, const si::SessionView*> views{{"main", &main}, {"child", &child}, {"grand", &grand}};
        auto kids = rc::ChildrenOf("main", kin, views);
        bool grandAt = std::any_of(kids.begin(), kids.end(), [](const rc::Child& k) { return k.session == "grand" && k.view && k.working; });
        Check(grandAt && rc::ChildrenOf("child", kin, views).empty(),
              "kin: the main card's subs include its subs' subs (their questions too); the child takes in none itself");
        // Its own answer alone naming its parent: still the main card's.
        std::map<std::string, rc::Kin> own{{"main", *good}, {"grand", rc::Kin{"grand", "child", {}}}};
        Check(rc::CardFor("grand", own, ids) == "main" && StepOf(CardWith(main, {&child, &grand}, own, ko), "session:grand"),
              "kin: a grandchild that names its parent itself is on the main card");
        // A line of parents that loops starts nowhere: each keeps its card.
        std::map<std::string, rc::Kin> loop{{"a", rc::Kin{"a", "b", {}}}, {"b", rc::Kin{"b", "a", {}}}};
        std::set<std::string> ab{"a", "b"};
        Check(rc::CardFor("a", loop, ab) == "a" && rc::CardFor("b", loop, ab) == "b", "kin: sessions naming each other keep their own cards");
    }

    // A sub keeps its number when Bloom names its session after its thread.
    {
        rc::Kin unnamed = *good;
        unnamed.kids[0].session.clear();
        rc::SubNumbers n;
        rc::Card c1 = MainCard(main, child, {{"main", unnamed}}, ko, true, &n);
        rc::Card c2 = MainCard(main, child, {{"main", *good}}, ko, true, &n);
        const rc::Step *before = StepOf(c1, "thread:t1"), *after = StepOf(c2, "session:child");
        Check(before && after && before->subNo > 0 && before->subNo == after->subNo && n.last == 4,
              "sub tags: a sub keeps its number when its session is named after its thread; no number is skipped");
    }

    // card.subtasks off: a Codex sub waiting on an answer keeps its one line (nothing else says so).
    {
        rc::Kin asking = *good;
        asking.kids[1].state = rc::KidState::Ask;
        rc::Card c = MainCard(main, child, {{"main", asking}}, ko, false);
        const rc::Step* wait = StepOf(c, "thread:t2");
        int subs = 0;
        for (auto& s : c.steps) subs += s.sub;
        std::wstring says = rc::Tr(ko, L"Codex 하위가 답을 기다리는 중, Lint cleanup",
                                   L"Codex subtask waiting for answer, Lint cleanup");
        Check(wait && wait->asks && subs == 1 && wait->subNo == 3 && wait->running == says,
              "subs off: a Codex sub waiting on an answer keeps its line, numbered; the other sub steps stay hidden");
    }

    // The words typed go to the session the row answered when they were begun.
    {
        auto same = [](const rc::SayTo& t, const char* to, bool over) { return t.session == to && t.over == over; };
        Check(same(rc::SayTarget("main", "child", true, false, true, "child"), "child", false) &&
                  same(rc::SayTarget("main", "child", true, false, false, ""), "child", true) &&
                  same(rc::SayTarget("main", "child", true, false, true, "grand"), "child", true) &&
                  same(rc::SayTarget("main", "main", false, false, true, "child"), "main", false) &&
                  same(rc::SayTarget("main", "main", true, false, false, ""), "main", true),
              "say: words begun for a question go there or nowhere (over, or another's now); words for the card stay its");
        Check(same(rc::SayTarget("main", "", false, true, true, "child"), "child", false) &&
                  same(rc::SayTarget("main", "", false, true, false, ""), "main", false) &&
                  same(rc::SayTarget("main", "", false, false, true, "grand"), "grand", false) &&
                  rc::RowFor("main", true, "child") == "child" && rc::RowFor("main", false, "child") == "main",
              "say: no words begun (choices only), or no target kept: what the row answers now");
    }
}

void RecordChecks(bool ko) {
    using namespace rc::records;
    si::json::Doc hello;
    Check(hello.Parse(Hello(true)) && hello.Root()["visibility"].IsTrue() && hello.Root()["approvals"].IsTrue() &&
              hello.Root()["companies"].Count() == 4 && hello.Root()["companies"].First().Next().Str() == "codex" &&
              hello.Root()["companies"].First().Next().Next().Str() == "omp" &&
              hello.Root()["companies"].First().Next().Next().Next().Str() == "pi",
          "hello advertises all card sources");
    auto feed = [](Record& r, std::string body, int second = 0) {
        r.Line("{\"timestamp\":" + std::to_string(kT0 + second * 1000) + "," + body + "}", kT0 + 30000);
    };
    auto card = [&](Record& r) { return rc::CardOf(r.state.view, ko, kT0 + 30000); };
    const char* start = R"("type":"event_msg","payload":{"type":"task_started","model_context_window":10000})";
    Record a{&kRollout};
    feed(
        a,
        R"("type":"session_meta","payload":{"id":"main","source":"vscode","model_provider":"local","cwd":"C:/project"})");
    feed(a, start);
    feed(a, R"("type":"turn_context","payload":{"model":"test-local","effort":"high"})");
    feed(
        a,
        R"("type":"response_item","payload":{"type":"function_call","name":"exec_command","call_id":"f","arguments":"{}"})",
        1);
    feed(a, R"("type":"event_msg","payload":{"type":"token_count","info":{"last_token_usage":{"total_tokens":4200}}})",
         2);
    auto running = card(a);
    Check(running.phase == rc::Phase::Work && !running.openable && running.steps.size() == 1 &&
              running.steps[0].icon == rc::Icon::Shell && !running.steps[0].endedAt && running.context == 42 &&
              running.model == L"test-local high" && running.company == "codex",
          "local model, effort, window and live command without terminal controls");
    feed(a, R"("type":"response_item","payload":{"type":"function_call_output","call_id":"f"})", 3);
    feed(
        a,
        R"("type":"response_item","payload":{"type":"custom_tool_call","name":"exec","input":"apply_patch","call_id":"g"})",
        4);
    feed(
        a,
        R"("type":"event_msg","payload":{"type":"item_completed","item":{"type":"FileChange","id":"edge","changes":{"src/test.txt":{}}}})",
        5);
    feed(a, R"("type":"response_item","payload":{"type":"custom_tool_call_output","call_id":"g"})", 5);
    auto changed = card(a);
    Check(changed.steps.size() == 2 && changed.filesChanged == 1 && changed.steps[0].endedAt == kT0 + 3000 &&
              changed.steps[1].icon == rc::Icon::Edit && changed.steps[1].endedAt == kT0 + 5000,
          "a native item replaces the wrapper, outputs match by call id");
    feed(a, R"("type":"response_item","payload":{"type":"function_call","name":"request_user_input","call_id":"q"})",
         6);
    Check(card(a).phase == rc::Phase::Ask, "waiting for user input");
    feed(a, R"("type":"response_item","payload":{"type":"function_call_output","call_id":"q"})", 7);
    Check(card(a).phase == rc::Phase::Work, "the reply resumes work");
    feed(a, R"("type":"event_msg","payload":{"type":"task_complete"})", 8);
    auto done = card(a);
    Check(done.phase == rc::Phase::Done && done.turnEnd == kT0 + 8000 && rc::Lingers(done, kT0 + 9000, 2000) &&
              !rc::Lingers(done, kT0 + 10000, 2000),
          "Codex completion and timeout");
    feed(a, start, 9);
    feed(a, R"("type":"event_msg","payload":{"type":"turn_aborted"})", 10);
    Check(card(a).phase == rc::Phase::Stopped && !card(a).failed && card(a).steps.empty(),
          "interruption starts no completion");
    for (auto mode : {R"("source":"exec")", R"("originator":"codex_exec")",
                      R"("source":{"subagent":{"thread_spawn":{"parent_thread_id":"main"}}})",
                      R"("cwd":"C:/Example/Bloom/ai/chat")"}) {
        Record r{&kRollout};
        feed(r, std::string(R"("type":"session_meta","payload":{"id":"ignored",)") + mode + "}");
        Check(r.state.skip, "no program, native agent or Bloom card");
    }
    Record parallel{&kRollout};
    feed(parallel, start);
    for (auto name : {"a", "b"})
        feed(parallel,
             std::string(
                 R"("type":"response_item","payload":{"type":"function_call","name":"exec_command","call_id":")") +
                 name + "\"}",
             1);
    feed(parallel,
         R"("type":"event_msg","payload":{"type":"item_completed","item":{"type":"CommandExecution","id":"a"}})", 2);
    auto& entries = parallel.state.view.map.entries;
    Check(entries.size() == 2 && entries[0].endedAt && !entries[1].endedAt,
          "a native completion does not take another parallel tool");
    feed(
        parallel,
        R"("type":"response_item","payload":{"type":"custom_tool_call","name":"exec","input":"apply_patch *** Add File: example","call_id":"wrapper"})",
        3);
    Check(entries.back().label.empty() && parallel.state.files.empty(), "wrapper text is never a patch label");
    feed(
        parallel,
        R"("type":"event_msg","payload":{"type":"item_completed","item":{"type":"FileChange","changes":{"new.txt":{}}}})",
        4);
    Check(entries.back().endedAt && !entries[1].endedAt, "a nameless native item finishes the wrapper");
    Record fork{&kRollout};
    feed(fork, R"("type":"session_meta","payload":{"id":"branch","forked_from_id":"main"})");
    feed(fork, start);
    feed(fork, R"("type":"turn_context","payload":{"model":"gpt-5.4-mini","effort":"low"})");
    feed(fork, R"("type":"event_msg","payload":{"type":"turn_aborted","thread_id":"main"})");
    Check(
        !fork.state.skip && card(fork).id == "branch" && fork.state.Active() && card(fork).model == L"GPT-5.4 Mini low",
        "a fork keeps its own identity and ignores the other thread's ending");
    Record b{&kMessages};
    auto user =
        R"("type":"message","message":{"role":"user","content":[{"type":"text","text":"Private draft words"}]})";
    feed(b, R"("type":"title","title":"proof","source":"user")");
    feed(b, R"("type":"session","id":"child","version":3,"cwd":"C:/paper")");
    feed(b, R"("type":"model_change","model":"sample/mini","contextWindow":2000)");
    feed(b, R"("type":"thinking_level_change","thinkingLevel":"medium")");
    feed(b, user, 1);
    feed(
        b,
        R"("type":"message","message":{"role":"assistant","stopReason":"toolUse","contextSnapshot":{"promptTokens":500},"content":[{"type":"toolCall","name":"read","arguments":{"path":"src/book.ts"},"id":"c"}]})",
        2);
    auto work = card(b);
    Check(work.title == L"proof" && work.model == L"mini medium" && work.context == 25 && work.steps.size() == 1 &&
              work.steps[0].icon == rc::Icon::Read && work.phase == rc::Phase::Work && !work.openable,
          "omp tool in progress");
    feed(b, R"("type":"custom","customType":"tool_approval_requested","data":{"toolCallId":"c"})", 2);
    auto approval = card(b);
    Check(approval.phase == rc::Phase::Ask && !approval.asking && !approval.canSay &&
              !rc::Covers(approval, nullptr, "child", "waiting", approval.turnStart, true) &&
              !rc::Covers(approval, nullptr, "child", "question", approval.turnStart, true),
          "omp terminal approval is a wait, not an answerable question");
    feed(b, R"("type":"custom","customType":"tool_approval_resolved","data":{"toolCallId":"other"})", 3);
    Check(card(b).phase == rc::Phase::Ask, "another decision cannot clear an omp wait");
    feed(b, R"("type":"custom","customType":"tool_approval_resolved","data":{"toolCallId":"c"})", 3);
    Check(card(b).phase == rc::Phase::Work, "omp resumes after a tool decision");
    feed(b, R"("type":"message","message":{"role":"toolResult","toolCallId":"c","isError":true})", 3);
    Check(card(b).steps.size() == 1 && card(b).steps[0].failed && b.state.Active(),
          "a tool error is not the end of an omp turn");
    feed(b, R"("type":"message","message":{"role":"assistant","stopReason":"stop"})", 4);
    Check(card(b).phase == rc::Phase::Done, "omp done");
    feed(b, user, 5);
    feed(b, R"("type":"message","message":{"role":"assistant","stopReason":"aborted"})", 6);
    Check(card(b).phase == rc::Phase::Stopped && !card(b).failed, "omp aborted");
    feed(b, user, 7);
    feed(b, R"("type":"message","message":{"role":"assistant","stopReason":"error"})", 8);
    Check(card(b).phase == rc::Phase::Stopped && card(b).failed, "omp failure is not a completion");
    feed(b, R"("type":"message","message":{"role":"assistant","stopReason":"toolUse"})", 9);
    Check(card(b).phase == rc::Phase::Work && card(b).turnStart == kT0 + 7000 && !card(b).failed,
          "an unmarked omp retry resumes the same turn");
    feed(b, R"("type":"custom","customType":"session_exit")", 10);
    feed(b, R"("type":"message","message":{"role":"assistant","stopReason":"stop"})", 11);
    Check(card(b).phase == rc::Phase::Stopped && card(b).turnEnd == kT0 + 10000 && !Live(b, kT0 + 11000, {}),
          "a late answer cannot revive an exited omp session");
    feed(b, user, 12);
    feed(b, R"("type":"custom","customType":"session_activation")", 13);
    feed(b, R"("type":"message","message":{"role":"toolResult","toolCallId":"c"})", 14);
    Check(card(b).phase == rc::Phase::Stopped && !b.state.Active() && !Live(b, kT0 + 14000, {}),
          "opening omp again closes an interrupted turn without a ghost card");
    feed(b, user, 14);
    feed(b, R"("type":"message","message":{"role":"assistant","stopReason":"stop"})", 15);
    feed(b, R"("type":"custom","customType":"session_exit")", 16);
    Check(card(b).phase == rc::Phase::Done && Live(b, kT0 + 16000, {}),
          "a completed new turn still covers its notification after exit");
    feed(b, R"("type":"title","title":"generated","source":"auto")", 15);
    feed(b, R"("type":"session_info","name":"generated")", 15);
    Check(card(b).title == L"omp", "omp generated titles are not user names");
    Record quiet{&kMessages};
    feed(quiet, R"("type":"session","id":"quiet","mode":"print")");
    Check(quiet.state.skip, "omp print metadata");
    Record sub{&kMessages};
    feed(sub, R"("type":"session","id":"ignored","parentSessionId":"main")");
    Check(sub.state.skip && PrintMode(L"omp.exe -p") && PrintMode(L"omp.exe --print") &&
              !PrintMode(L"omp.exe --mode rpc"),
          "native omp subagents and print switches");
    Record pi{&kPi};
    feed(pi, R"("type":"session","id":"child","version":3,"mode":"rpc","parentSession":"C:/old.jsonl")");
    feed(pi, R"("type":"model_change","modelId":"sample","provider":"local")");
    feed(pi, user, 1);
    auto first = card(pi);
    Check(first.id == work.id && first.company == "pi" &&
              rc::CardKey(first.company, first.id) != rc::CardKey(work.company, work.id) && first.title == L"pi" &&
              first.model == L"sample" && !first.openable && !first.stoppable && !first.canSay &&
              rc::Covers(first, nullptr, "child", "start", first.turnStart, false),
          "pi uses the header id on the wire but not as a terminal or T3 key");
    feed(pi, R"("type":"session_info","id":"entry","name":"named")", 2);
    feed(
        pi,
        R"("type":"message","message":{"role":"assistant","stopReason":"toolUse","usage":{"input":100,"cacheRead":33},"content":[{"type":"toolCall","id":"p","name":"edit","arguments":{"path":"src/test.cpp"}}]})",
        3);
    feed(pi, R"("type":"message","message":{"role":"toolResult","toolCallId":"p","isError":false})", 4);
    auto edited = card(pi);
    Check(edited.title == L"named" && edited.contextTokens == 133 && edited.filesChanged == 1 &&
              edited.steps.size() == 1 && edited.steps.front().endedAt == kT0 + 4000 &&
              Live(pi, kT0 + 300000, {{&kMessages, kT0, true}}) && !Live(pi, kT0 + kQuiet + 5000, {}),
          "pi tool results keep the turn open; no dependency on unrelated processes");
    feed(pi, R"("type":"message","message":{"role":"assistant","stopReason":"stop","content":[]})", 5);
    feed(pi, R"("type":"session_shutdown")", 6);
    Check(card(pi).phase == rc::Phase::Done && card(pi).turnEnd == kT0 + 5000 &&
              rc::Covers(card(pi), nullptr, "child", "done", first.turnStart, true),
          "pi shutdown preserves a finished turn");
    feed(pi, user, 7);
    feed(pi, R"("type":"message","message":{"role":"assistant","stopReason":"aborted"})", 8);
    Check(card(pi).phase == rc::Phase::Stopped && !card(pi).failed && card(pi).steps.empty(),
          "pi abort clears the prior turn");
    feed(pi, user, 9);
    feed(pi, R"("type":"session_close")", 10);
    Check(card(pi).phase == rc::Phase::Stopped && !rc::Covers(card(pi), nullptr, "child", "done", kT0 + 9000, true),
          "a pi session closed during a turn is not a completion");
    Record named{&kPi};
    feed(named, R"("type":"session","id":"named","cwd":"C:/paper")");
    feed(named, R"("type":"session_info","name":"Private draft...")");
    feed(named, user, 1);
    Check(card(named).title == L"pi" && named.state.view.title.empty(), "a truncated first message is no title");
    feed(named, R"("type":"session_info","name":"[tag] PRIVATE draft words")", 2);
    Check(named.state.view.title.empty(), "a copied title after the opening stays out of the view");
    feed(named, R"("type":"session_info","name":"/skill:x private draft")", 3);
    Check(named.state.view.title.empty(), "a prefix cannot make the opening a name");
    feed(named, R"("type":"session_info","name":"Some longer prefix with Private draft words")", 3);
    Check(named.state.view.title.empty(), "a whole opening embedded in a longer name stays private");
    Record cjk{&kPi};
    feed(cjk, R"("type":"session","id":"cjk")");
    feed(cjk, R"("type":"message","message":{"role":"user","content":"非公開草稿"})", 1);
    feed(cjk, R"("type":"session_info","name":"作業記録「非公開草稿」確認")", 2);
    Check(cjk.state.view.title.empty(), "an embedded opening needs no whitespace boundary");
    feed(named, R"("type":"session_info","name":"[tag] Payment page")", 4);
    Check(card(named).title == L"Payment page", "an independent name can replace the automatic title");
    feed(named, user, 5);
    feed(named, R"("type":"message","id":"e1","message":{"role":"assistant","stopReason":"error"})", 6);
    feed(named, R"("type":"context_edit","targetId":"e2","replacement":null)", 7);
    feed(named, R"("type":"context_edit","targetId":"e1","replacement":{})", 8);
    feed(named, R"("type":"context_edit","targetId":"e1")", 8);
    Check(card(named).failed && !named.state.Active(), "a retry must drop the failed answer itself");
    feed(named, R"("type":"context_edit","targetId":"e1","replacement":null)", 9);
    Check(card(named).turnStart == kT0 + 5000 && card(named).phase == rc::Phase::Work && !card(named).failed &&
              Live(named, kT0 + 9000, {}) && !Live(named, kT0 + 9000 + kRetryQuiet, {}),
          "pi retries from the latest user time, with a shorter idle limit");
    feed(
        named,
        R"("type":"message","message":{"role":"assistant","stopReason":"length","content":[{"type":"toolCall","id":"f","name":"write"}]})",
        10);
    Check(named.state.Active() && card(named).steps.size() == 1 && Live(named, kT0 + kRetryQuiet + 20000, {}),
          "length with a pending tool is still work");
    feed(named, R"("type":"message","message":{"role":"toolResult","toolCallId":"f"})", 11);
    feed(named, R"("type":"message","message":{"role":"assistant","stopReason":"stop"})", 12);
    Check(rc::Covers(card(named), nullptr, "named", "done", kT0 + 5000, true) && card(named).turnEnd == kT0 + 12000,
          "the retried turn has one completion under the raw id");
    feed(named, user, 13);
    feed(named, R"("type":"message","message":{"role":"assistant","stopReason":"length"})", 14);
    Check(card(named).phase == rc::Phase::Stopped && card(named).failed, "length without a tool ends the turn");
    Record copied{&kPi};
    feed(copied, R"("type":"session","id":"fork","parentSession":"old.jsonl")", 10);
    feed(copied, user, 1);
    feed(copied, R"("type":"message","message":{"role":"assistant","stopReason":"stop"})", 2);
    feed(copied, user, 3);
    feed(copied, R"("type":"message","message":{"role":"user","attribution":"agent"})", 11);
    Check(!copied.state.view.map.turnStartedAt, "neither a copied turn nor an internal reminder starts a new card");
    feed(copied, user, 12);
    Check(copied.state.Active() && card(copied).turnStart == kT0 + 12000, "the fork's own user starts its card");
    auto kin = rc::ParseKin(
        R"({"t":"kin","session":"main","kids":[{"company":"pi","thread":"t","session":"child","state":"run"}]})");
    Check(kin && kin->kids.size() == 1 && kin->kids[0].session.empty() && kin->kids[0].thread == "t" &&
              rc::CardFor("child", {{"main", *kin}}, {"main", "child"}) == "child",
          "a pi thread cannot claim another provider's raw session id");
    feed(a, start, 11);
    feed(a, R"("type":"response_item","payload":{"type":"function_call","name":"update_plan","call_id":"plan"})", 12);
    Check(!Live(a, kT0 + 300000, {}) && Live(a, kT0 + 300000, {{&kRollout, kT0, false}}) &&
              !Live(a, kT0 + 2000000, {{&kRollout, kT0, false}}),
          "process lifetime and orphan limits");
    for (bool native : {false, true}) {
        auto main = native ? fork.state.view : ::Session(false);
        main.id = "parent";
        auto child = a.state.view;
        child.id = "child";
        rc::Kin family;
        family.session = "parent";
        rc::Kid k;
        k.session = "child";
        k.company = "codex";
        k.state = rc::KidState::Run;
        family.kids.push_back(k);
        std::map<std::string, rc::Kin> kin{{"parent", family}};
        std::map<std::string, const si::SessionView*> views{{"parent", &main}, {"child", &child}};
        auto c = rc::CardOf(main, ko);
        rc::TakeIn(c, rc::ChildrenOf("parent", kin, views), ko);
        Check(rc::CardFor("child", kin, {"parent", "child"}) == "parent" && c.kidsRunning == 1 && !c.steps.empty() &&
                  c.steps.back().sub && c.steps.back().icon == rc::Icon::Todo,
              native ? "real steps on a Codex parent" : "real steps on a Claude parent");
    }
}

struct Shot {
    rc::Card card;
    std::optional<rc::Ask> ask;
    rc::View view;
    Ms now;
    rc::Pointer ptr;
    std::optional<rc::Motion> motion;  // a moment of a change (the window's frames)
    bool icon = false;                 // folded as its mark alone (pill.width = icon)
};

bool SavePng(IWICImagingFactory* wic, IWICBitmap* bitmap, const wchar_t* path) {
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&frame, nullptr)) ||
        FAILED(frame->Initialize(nullptr)) || FAILED(frame->WriteSource(bitmap, nullptr)) || FAILED(frame->Commit()) ||
        FAILED(enc->Commit()))
        return false;
    return true;
}

const rc::Motion* MotionOf(const Shot& s) { return s.motion ? &*s.motion : nullptr; }
const rc::Ask* AskOf(const Shot& s) { return s.ask ? &*s.ask : nullptr; }

// How the pictures are drawn.
struct Options {
    rc::Style style = rc::Style::kDefault;
    uint32_t accentDark = 0xFFE4E4E4, accentLight = 0xFF2E2E2E;  // Bloom's gray
    bool solid = false;
    float scale = 2;
    float width = 0;                                     // of the open cards in the picture; 0: as the theme has them
    int see = bloom::kOwnSee, cards = bloom::kOwnCards;  // Bloom's 유리 투명도 and 카드 투명도
    bloom::UsageShape gauge = bloom::UsageShape::kLine;
};
constexpr rc::Style kStyles[] = {rc::Style::kDefault, rc::Style::kGlass};

const char* NameOf(rc::Style style) {
    return style == rc::Style::kGlass ? "glass" : "default";
}

rc::Palette Colours(const Options& o, bool light) {
    return rc::MakePalette(
        {o.style, light, light ? o.accentLight : o.accentDark, o.solid ? -1 : o.see, o.cards, true, o.gauge});
}

// A shot drawn at the dc's transform as the cards' window shows it. A card's body is a plain rectangle that the
// window's clip cuts to the card's shape; here a layer of that shape does. `desk`: the colour behind the card, for its
// shadows on it and the glass over it (0: neither).
rc::Laid Shown(ID2D1Factory1* d2d,
               ID2D1DeviceContext* dc,
               rc::Painter& painter,
               const Shot& s,
               const rc::Palette& p,
               bool ko,
               bool ring,
               uint32_t desk = 0) {
    rc::Laid at = painter.Run(nullptr, s.card, AskOf(s), s.view, p, s.now, s.ptr, ko, false, MotionOf(s));
    float r = s.view == rc::View::Pill ? rc::kPillH / 2 : rc::CardRadius(p);
    if (desk) painter.Shadows(dc, p, at.w, at.h, r);
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(d2d->CreateRoundedRectangleGeometry({{0, 0, at.w, at.h}, r, r}, &shape))) return at;
    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape.Get()), nullptr);
    if (desk && p.Glass()) {
        ComPtr<ID2D1SolidColorBrush> glass;
        dc->CreateSolidColorBrush(si::draw_impl::Color(bloom::Frosted(p.look, desk)), &glass);
        dc->FillRectangle({0, 0, at.w, at.h}, glass.Get());
    }
    rc::Laid L = painter.Run(dc, s.card, AskOf(s), s.view, p, s.now, s.ptr, ko, ring, MotionOf(s));
    dc->PopLayer();
    return L;
}

// Rows of shots, each theme a band (dark over light), into a PNG.
bool Render(ID2D1Factory1* d2d,
            IWICImagingFactory* wic,
            rc::Painter& painter,
            const std::vector<std::vector<Shot>>& rows,
            bool ko,
            const Options& o,
            const wchar_t* path) {
    constexpr float kGap = 48, kMargin = 48;  // room for the shadows
    // Each theme a band: measure the band's height from its cards.
    float bandW = 0, bandH = 0;
    std::vector<float> rowH;
    rc::Palette dark = Colours(o, false), light = Colours(o, true);
    if (o.width > 0) dark.size.w = light.size.w = o.width;
    painter.SamePill(dark.size.w);
    for (auto& row : rows) {
        float w = kMargin, h = 0;
        for (auto& s : row) {
            painter.IconPill(s.icon);
            rc::Laid L = painter.Run(nullptr, s.card, AskOf(s), s.view, dark, s.now, s.ptr, ko, false, MotionOf(s));
            painter.IconPill(false);
            w += L.w + kGap;
            h = std::max(h, L.h);
        }
        bandW = std::max(bandW, w - kGap + kMargin);
        rowH.push_back(h);
        bandH += h + kGap;
    }
    bandH += 2 * kMargin - kGap;
    UINT W = UINT(bandW * o.scale), H = UINT(2 * bandH * o.scale);

    ComPtr<IWICBitmap> bitmap;
    wic->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap);
    ComPtr<ID2D1RenderTarget> rt;
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96, 96);
    if (!bitmap || FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), rp, &rt))) return false;
    ComPtr<ID2D1DeviceContext> dc;
    if (FAILED(rt.As(&dc))) return false;
    dc->BeginDraw();
    for (int theme = 0; theme < 2; theme++) {
        const rc::Palette& p = theme ? light : dark;
        const uint32_t desk = theme ? 0xFFC9CED6 : 0xFF3A4048;  // behind the cards
        float top = theme * bandH;
        dc->SetTransform(D2D1::Matrix3x2F::Scale(o.scale, o.scale));
        ComPtr<ID2D1SolidColorBrush> ground;
        dc->CreateSolidColorBrush(si::draw_impl::Color(desk), &ground);
        dc->FillRectangle({0, top, bandW, top + bandH}, ground.Get());
        float y = top + kMargin;
        for (size_t r = 0; r < rows.size(); r++) {
            float x = kMargin;
            for (auto& s : rows[r]) {
                dc->SetTransform(D2D1::Matrix3x2F::Translation(x, y) * D2D1::Matrix3x2F::Scale(o.scale, o.scale));
                painter.IconPill(s.icon);
                rc::Laid L = Shown(d2d, dc.Get(), painter, s, p, ko, true, desk);
                painter.IconPill(false);
                x += L.w + kGap;
            }
            y += rowH[r] + kGap;
        }
    }
    HRESULT hr = dc->EndDraw();
    if (FAILED(hr)) {
        std::fprintf(stderr, "draw failed: 0x%08lx\n", hr);
        return false;
    }
    if (!SavePng(wic, bitmap.Get(), path)) return false;
    std::printf("wrote %ls (%ux%u)\n", path, W, H);
    return true;
}

// The same live sample at full size in both palettes, then a compact overview of all looks.
bool Marks(ID2D1Factory1* factory,
           IDWriteFactory* write,
           IWICImagingFactory* wic,
           rc::Painter& painter,
           const Options& options,
           const wchar_t* path) {
    constexpr UINT width = 1584, band = 690;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1DeviceContext> dc;
    auto props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(wic->CreateBitmap(width, 2 * band, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)) ||
        FAILED(factory->CreateWicBitmapRenderTarget(bitmap.Get(), props, &target)) || FAILED(target.As(&dc)))
        return false;
    ComPtr<IDWriteTextFormat> font;
    if (FAILED(write->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                       DWRITE_FONT_STRETCH_NORMAL, 18, L"ko-KR", &font)))
        return false;
    font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    dc->BeginDraw();
    for (int theme = 0; theme < 2; ++theme) {
        const uint32_t desk = theme ? 0xFFC9CED6 : 0xFF3A4048;
        const float y = float(theme * band);
        ComPtr<ID2D1SolidColorBrush> brush;
        if (FAILED(dc->CreateSolidColorBrush(si::draw_impl::Color(desk), &brush))) return false;
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->FillRectangle({0, y, float(width), y + band}, brush.Get());
        auto label = [&](float x, float top, PCWSTR value) {
            dc->SetTransform(D2D1::Matrix3x2F::Identity());
            brush->SetColor(si::draw_impl::Color(Colours(options, theme).look.text));
            dc->DrawText(value, UINT32(wcslen(value)), font.Get(), {x - 160, top, x + 160, top + 32}, brush.Get());
        };
        auto sample = [&](int i, rc::Style style, float x, float top, float scale, rc::View view) {
            auto o = options;
            o.style = style;
            auto palette = Colours(o, theme);
            auto v = Session(false);
            v.title = L"결제 테스트";
            v.company = i == 0 ? "claude" : i == 1 ? "codex" : "omp";
            v.statusFiles = i == 0;
            if (i) {
                v.map.model = i == 1 ? "gpt-5.4" : "mini";
                v.effort = "high";
                v.context = 32;
            }
            v.map.entries.back().label = L"단위 테스트";
            auto card = rc::CardOf(v, true);
            card.stoppable = card.openable = card.canSay = true;
            Shot shot{card, {}, view, kT0 + 12000};
            shot.ptr.on = view == rc::View::Card;
            painter.SamePill(palette.size.w);
            dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                             D2D1::Matrix3x2F::Translation(x - palette.size.w * scale / 2, top));
            Shown(factory, dc.Get(), painter, shot, palette, true, true, desk);
        };
        for (int i = 0; i < 3; ++i) {
            float x = 280 + i * 512.0f;
            label(x, y + 22, i == 0 ? L"Claude Code" : i == 1 ? L"Codex" : L"omp");
            sample(i, options.style, x, y + 68, 1, rc::View::Pill);
            sample(i, options.style, x, y + 134, 1, rc::View::Card);
        }
        constexpr PCWSTR names[] = {L"Default", L"Glass"};
        for (int i = 0; i < 2; ++i) {
            float x = 408 + i * 768.0f;
            label(x, y + 462, names[i]);
            for (int j = 0; j < 3; ++j) sample(j, kStyles[i], x, y + 506 + 52 * float(j), .73f, rc::View::Pill);
        }
    }
    return SUCCEEDED(dc->EndDraw()) && SavePng(wic, bitmap.Get(), path);
}

// One card drawn alone at twice the size: its pixels, and its layout from the drawing pass.
struct Picture {
    std::vector<uint8_t> px;
    UINT w = 0, h = 0;
    rc::Laid laid;
};

Picture Draw1(ID2D1Factory1* d2d,
              IWICImagingFactory* wic,
              rc::Painter& painter,
              const Shot& s,
              const rc::Palette& p,
              bool ko) {
    Picture out;
    painter.IconPill(s.icon);
    rc::Laid L = painter.Run(nullptr, s.card, AskOf(s), s.view, p, s.now, s.ptr, ko, false, MotionOf(s));
    out.w = UINT(std::ceil(L.w * 2));
    out.h = UINT(std::ceil(L.h * 2));
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<ID2D1DeviceContext> dc;
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96, 96);
    if (FAILED(wic->CreateBitmap(out.w, out.h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bitmap)) ||
        FAILED(d2d->CreateWicBitmapRenderTarget(bitmap.Get(), rp, &rt)) || FAILED(rt.As(&dc)))
        return out;
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0));
    dc->SetTransform(D2D1::Matrix3x2F::Scale(2, 2));
    out.laid = Shown(d2d, dc.Get(), painter, s, p, ko, false);
    painter.IconPill(false);
    if (FAILED(dc->EndDraw())) return out;
    out.px.resize(size_t(out.w) * out.h * 4);
    bitmap->CopyPixels(nullptr, out.w * 4, UINT(out.px.size()), out.px.data());
    return out;
}

// Whether two pictures are the same in the pixel rows from `top` to `bottom` (DIPs; all of them by default).
bool SamePixels(const Picture& a, const Picture& b, float top = 0, float bottom = 1e9f) {
    if (a.w != b.w || a.h != b.h || a.px.empty() || b.px.empty()) return false;
    size_t row = size_t(a.w) * 4;
    size_t from = size_t(std::clamp(top * 2, 0.0f, float(a.h))), to = size_t(std::clamp(bottom * 2, 0.0f, float(a.h)));
    for (size_t y = from; y < to; y++)
        if (!std::equal(a.px.begin() + y * row, a.px.begin() + (y + 1) * row, b.px.begin() + y * row)) return false;
    return true;
}

// Whether two pictures differ by no more than `by` in any channel of any pixel: the same picture, up to an edge's
// shift by a small fraction of a pixel (a fade, or a part drawn elsewhere, differs by far more). Text is drawn at steps
// of a pixel, so such a shift may take a gliding icon on to the next: the edge of one icon may differ more.
bool NearPixels(const Picture& a, const Picture& b, int by) {
    constexpr int kIconEdge = 150;  // pixels
    if (a.w != b.w || a.h != b.h || a.px.empty() || b.px.empty()) return false;
    int more = 0;
    for (size_t i = 0; i < a.px.size(); i += 4) {
        bool same = true;
        for (size_t c = i; c < i + 4; c++) same = same && std::abs(int(a.px[c]) - int(b.px[c])) <= by;
        if (!same && ++more > kIconEdge) return false;
    }
    return true;
}

bool SameHits(const rc::Laid& a, const rc::Laid& b) {
    auto close = [](float x, float y) { return std::fabs(x - y) < 0.01f; };
    auto same = [&](const D2D1_RECT_F& x, const D2D1_RECT_F& y) {
        return close(x.left, y.left) && close(x.top, y.top) && close(x.right, y.right) && close(x.bottom, y.bottom);
    };
    if (a.hits.size() != b.hits.size() || !same(a.field, b.field)) return false;
    for (size_t i = 0; i < a.hits.size(); i++)
        if (a.hits[i].act != b.hits[i].act || !same(a.hits[i].r, b.hits[i].r)) return false;
    return true;
}

// Whether two cards have the same places, wherever each lies.
bool SameActs(const rc::Laid& a, const rc::Laid& b) {
    return std::equal(a.hits.begin(), a.hits.end(), b.hits.begin(), b.hits.end(),
                      [](const rc::Hit& x, const rc::Hit& y) { return x.act == y.act; });
}

}  // namespace

// Which window filling the cards' monitor keeps them away (rc::FullscreenApp), with the styles seen on the screen.
void FullscreenChecks() {
    const LONG_PTR unity = 0x16CF0000, popup = 0x94000000, captionOnly = 0x14C00000;
    Check(!rc::FullscreenApp(unity, QUNS_BUSY) && !rc::FullscreenApp(unity, QUNS_PRESENTATION_MODE),
          "fullscreen: Unity's restored window filling the screen (title bar, sizing frame) does not keep the cards away");
    Check(rc::FullscreenApp(unity, QUNS_RUNNING_D3D_FULL_SCREEN),
          "fullscreen: a framed window keeps them away while Direct3D holds the screen");
    Check(rc::FullscreenApp(popup, QUNS_BUSY) && rc::FullscreenApp(captionOnly, QUNS_BUSY) &&
              rc::FullscreenApp(popup, QUNS_PRESENTATION_MODE),
          "fullscreen: a borderless one (a game, a video) keeps them away as before");
    Check(!rc::FullscreenApp(popup, QUNS_ACCEPTS_NOTIFICATIONS) && !rc::FullscreenApp(popup, QUNS_QUIET_TIME),
          "fullscreen: not while Windows says no fullscreen app runs");
}

// Where the cards go clear of what lies along the monitor's edges (rc::Clear): an island at the top edge over the
// top-right column moves the stack below it, and only a stack that would touch it.
void PlaceChecks() {
    const rc::Box mon{0, -40, 1000, 840}, area{0, 0, 1000, 800};  // the work area starts 40 below the monitor's top
    const std::vector<rc::Size> two{{300, 100}, {300, 60}};
    const float margin = 12, gap = 8;
    auto lay = [&](rc::Anchor a) { return [&, a](rc::Box in) { return rc::Stack(two, a, in, margin, gap); }; };
    const rc::Box island{600, -40, 380, 90};  // along the top edge, reaching 50 into the work area
    rc::Box room = rc::Clear(lay(rc::Anchor::TopRight), area, mon, margin, gap, {island});
    auto boxes = rc::Stack(two, rc::Anchor::TopRight, room, margin, gap);
    Check(boxes[0].y == island.Bottom() + gap, "place: the stack starts a gap below an island over its column");
    Check(boxes[1].y == boxes[0].Bottom() + gap, "place: the next card below it as before");
    room = rc::Clear(lay(rc::Anchor::TopLeft), area, mon, margin, gap, {island});
    Check(room.y == area.y && room.h == area.h, "place: a stack on the other side stays where it was");
    room = rc::Clear(lay(rc::Anchor::BottomRight), area, mon, margin, gap, {island});
    Check(room.y == area.y, "place: a stack from the bottom that does not reach it stays");
    const rc::Box floating{600, 50, 300, 60};  // over the stack but off every edge: not along one
    Check(rc::EdgeOf(floating, mon) == rc::Edge::None, "place: a shape off the edges is not along one");
    room = rc::Clear(lay(rc::Anchor::TopRight), area, mon, margin, gap, {floating});
    Check(room.y == area.y, "place: nothing moves for a shape off the edges");
    const rc::Box bar{0, 770, 1000, 70};  // a taskbar slid out over the bottom of the work area
    room = rc::Clear(lay(rc::Anchor::BottomRight), area, mon, margin, gap, {bar});
    boxes = rc::Stack(two, rc::Anchor::BottomRight, room, margin, gap);
    Check(boxes[0].Bottom() == bar.y - gap, "place: a stack from the bottom ends a gap above a taskbar slid out");
    const rc::Box side{960, 100, 40, 300};  // an island along the right edge
    room = rc::Clear(lay(rc::Anchor::TopRight), area, mon, margin, gap, {side});
    boxes = rc::Stack(two, rc::Anchor::TopRight, room, margin, gap);
    Check(boxes[0].Right() == side.x - gap, "place: a stack moves left of an island along the right edge");
    // card.position = awayFromTaskbar: the centre across the monitor from its taskbar, shown or auto-hidden
    const RECT screen{0, 0, 2560, 1440};
    Check(rc::TopEdge({0, 0, 2560, 56}, screen) && rc::TopEdge({0, -54, 2560, 2}, screen),
          "away: a taskbar along the top, shown or hidden above it");
    Check(!rc::TopEdge({0, 1384, 2560, 1440}, screen) && !rc::TopEdge({0, 1438, 2560, 1494}, screen),
          "away: one along the bottom, shown or hidden below it");
    Check(!rc::TopEdge({0, 0, 56, 1440}, screen), "away: one down a side is not at the top");
    Check(rc::TopEdge({-1920, -1080, 0, -1024}, {-1920, -1080, 0, 0}),
          "away: on a monitor left of and above the main one");
    Check(rc::AwayFrom(true) == rc::Anchor::BottomCenter && rc::AwayFrom(false) == rc::Anchor::TopCenter,
          "away: the bottom centre under a top taskbar, else the top centre");
}

// The cards in a row (card.arrange = row): from the place's corner inwards, tops or bottoms aligned, from the middle
// out at the centre places; an island over a top-centre row moves the row below it.
void RowChecks() {
    const rc::Box mon{0, -40, 1000, 840}, area{0, 0, 1000, 800};
    const std::vector<rc::Size> three{{300, 100}, {200, 60}, {250, 80}};
    const float margin = 12, gap = 8;
    auto b = rc::Row(three, rc::Anchor::TopRight, area, margin, gap);
    Check(b[0].Right() == area.Right() - margin && b[1].Right() == b[0].x - gap && b[2].Right() == b[1].x - gap,
          "row: at the top right the first card at the corner, the next ones to its left");
    Check(b[0].y == margin && b[1].y == margin && b[2].y == margin, "row: a top place's cards align their tops");
    b = rc::Row(three, rc::Anchor::BottomLeft, area, margin, gap);
    Check(b[0].x == margin && b[1].x == b[0].Right() + gap && b[2].x == b[1].Right() + gap,
          "row: at the bottom left the next ones to the first card's right");
    Check(b[0].Bottom() == area.Bottom() - margin && b[1].Bottom() == b[0].Bottom() && b[2].Bottom() == b[0].Bottom(),
          "row: a bottom place's cards align their bottoms");
    const std::vector<rc::Size> four{{300, 100}, {200, 60}, {250, 80}, {150, 40}};
    b = rc::Row(four, rc::Anchor::TopCenter, area, margin, gap);
    Check(b[2].Right() + gap == b[0].x && b[0].Right() + gap == b[1].x && b[1].Right() + gap == b[3].x,
          "row: at the centre the first in the middle, then right, left, right");
    Check(b[2].x - area.x == area.Right() - b[3].Right(), "row: the centre's row as a whole centred");
    auto stacked = rc::Stack(three, rc::Anchor::MiddleLeft, area, margin, gap);
    b = rc::Row(three, rc::Anchor::MiddleLeft, area, margin, gap);
    Check(b[1].x == stacked[1].x && b[1].y == stacked[1].y && !rc::Across(rc::Anchor::MiddleRight, true) &&
              rc::Across(rc::Anchor::BottomCenter, true) && !rc::Across(rc::Anchor::TopLeft, false),
          "row: the middle places stack");
    const rc::Box island{350, -40, 300, 90};  // along the top edge in the middle, reaching 50 into the work area
    auto lay = [&](rc::Box in) { return rc::Row(three, rc::Anchor::TopCenter, in, margin, gap); };
    rc::Box room = rc::Clear(lay, area, mon, margin, gap, {island});
    b = rc::Row(three, rc::Anchor::TopCenter, room, margin, gap);
    Check(b[0].y == island.Bottom() + gap && b[1].y == b[0].y && b[2].y == b[0].y,
          "row: a top-centre row reaching an island goes a gap below it");
    Check(rc::RoomAcross(area, margin) == area.w - 2 * margin, "row: the room across is the width less the margins");
}

// Every theme's colours, dark and light, with Bloom's seven accents, at every step of its glass, without glass, and
// with a glass that holds nothing down (no frost): each word at 4.5:1, each mark at 3:1 on what it is drawn on, over
// the hardest windows (bloom::LeastContrast). A piece of a frame's glass lets more of the window through: the words on
// one have 3.5:1.
void ColourChecks() {
    for (rc::Style style : kStyles) {
        double words = 21, marks = 21, pieces = 21;
        std::string word, mark, piece;
        auto one = [&](const rc::LookKey& key) {
            const rc::Palette p = rc::MakePalette(key);
            const bloom::Look& k = p.look;
            const bloom::Tones& t = p.tones;
            std::string at = std::string(key.light ? "light" : "dark") + ", see " + std::to_string(key.see) +
                             (key.held ? "" : ", not held");
            auto least = [&](double& worst, std::string& where, const char* what, double r) {
                if (r < worst) worst = r, where = what + (", " + at);
            };
            // The header and the buttons lie on the panel, the rest on the groups' region.
            using bloom::On;
            constexpr On group = On::kRegion, head = On::kPanel;
            const bloom::Fill seat = bloom::Flat(k.tile);
            auto reads = [&](const char* what, uint32_t ink, On where, std::initializer_list<bloom::Fill> on) {
                for (bloom::Fill plane : on) least(words, word, what, bloom::LeastContrast(ink, k, plane, where));
            };
            auto seen = [&](const char* what, uint32_t ink, On where, std::initializer_list<bloom::Fill> on) {
                for (bloom::Fill plane : on) least(marks, mark, what, bloom::LeastContrast(ink, k, plane, where));
            };
            reads("the headline", k.text, head, {{}});
            reads("the clock", k.faint, head, {{}});
            reads("the unlit headline", k.quiet, head, {{}});
            reads("Open", k.dim, head, {{}});
            reads("what went wrong", p.bad, head, {{}});
            for (bloom::Fill plane : {k.piece.fill, k.pieceOver, bloom::Flat(k.plane2)})
                least(k.framed ? pieces : words, k.framed ? piece : word, "a button's word",
                      bloom::LeastContrast(k.text, k, plane, head));
            reads("the main button's word", t.mainInk, head, {t.main.fill, t.mainOver});
            auto asked = [&](uint32_t tint) { return bloom::Flat(bloom::Joined(tint, k.leadPane)); };
            const auto choice = asked(k.tile), hover = asked(bloom::Joined(k.plane1, k.tile));
            const auto on = asked(k.tileOn), hot = asked(k.tileOnHover), well = asked(k.well);
            reads("what is asked", k.text, group, {asked(0), well, choice, hover, on, hot});
            reads("a choice under the pointer", k.dim, group, {hover});
            reads("a step", k.faint, group, {{}});
            reads("the step under way", k.text, group, {{}});
            reads("the faint ink", k.faint, group, {asked(0), well, choice});
            reads("a step that failed", k.danger.word, group, {{}});
            for (uint32_t ink : {k.text, k.faint}) least(words, word, "words typed", bloom::Contrast(ink, p.field));
            for (uint32_t logo : {p.logo, p.codexLogo, p.inkLogo}) {
                seen("a logo", logo, head, {seat});
                seen("a logo on a question", logo, group, {choice});
            }
            seen("the done mark", p.done, head, {{}});
            seen("the turning ring", p.mark, head, {seat});
            seen("the gauge and the asking mark", p.mark, group, {{}, asked(0), choice});
            seen("the line round a picked choice", p.picked, group, {asked(0), on, hot});
        };
        for (const bloom::AccentPreset& preset : bloom::kAccentPresets)
            for (bool isLight : {false, true}) {
                uint32_t accent = isLight ? preset.pair.light : preset.pair.dark;
                one({style, isLight, accent});
                for (int see = 0; see <= 100; see += 5)
                    for (bool held : {true, false})
                        for (int cards : {bloom::kOwnCards, 0, 50, 100})
                            one({style, isLight, accent, see, cards, held});
            }
        std::string name = NameOf(style);
        Check(words >= bloom::kWordContrast,
              (name + ": every word at 4.5:1 or more (lowest " + std::to_string(words) + ", " + word + ")").c_str());
        Check(marks >= bloom::kMarkContrast,
              (name + ": every mark at 3:1 or more (lowest " + std::to_string(marks) + ", " + mark + ")").c_str());
        if (!piece.empty())
            Check(pieces >= 3.5, (name + ": every word on a piece of its glass at 3.5:1 or more (lowest " +
                                  std::to_string(pieces) + ", " + piece + ")")
                                     .c_str());
        const bloom::Look &own = bloom::LookFor(style, true),
                          at = rc::MakePalette({style, false, 0xFFE4E4E4, bloom::kOwnSee, bloom::kOwnCards, true}).look;
        Check(at.panel == own.panel && at.frost == own.frost,
              (name + ": at Bloom's own glass a card is the look as it is").c_str());
    }
    auto from = [](std::wstring_view key) { return bloom::StyleOf(key); };
    Check(from(L"default") == rc::Style::kDefault && from(L"dew") == rc::Style::kGlass &&
              from(L"pebble") == rc::Style::kGlass && from(L"") == rc::Style::kDefault &&
              from(L"marble") == rc::Style::kDefault,
          "themes: from pill.uiStyle, a stored name that went shows glass, an unknown one the default");
}

// Every shot in every theme: what a click reaches lies on the card, and what lights up under the pointer is the thing
// drawn there; the pointer coming onto a card moves nothing.
void PlaceHits(ID2D1Factory1* d2d,
               IWICImagingFactory* wic,
               rc::Painter& painter,
               const std::vector<std::vector<Shot>>& rows,
               bool ko,
               const Options& given) {
    for (rc::Style style : kStyles) {
        Options o = given;
        o.style = style;
        o.solid = true;
        const rc::Palette p = Colours(o, false);
        painter.SamePill(p.size.w);
        bool inside = true, lit = true, steady = true;
        std::string where;
        int row = 0, col = 0;
        auto wrong = [&](const char* what, rc::Act act) {
            if (where.empty())
                where = " (row " + std::to_string(row) + ", shot " + std::to_string(col) + ", act " +
                        std::to_string(int(act)) + ": " + what + ")";
            return false;
        };
        for (auto& shots : rows) {
            col = 0;
            for (Shot s : shots) {
                col++;
                s.ptr = {};
                Picture rest = Draw1(d2d, wic, painter, s, p, ko);
                for (const rc::Hit& h : rest.laid.hits)
                    if (h.r.left < 0 || h.r.top < 0 || h.r.right > rest.laid.w + 0.01f ||
                        h.r.bottom > rest.laid.h + 0.01f || h.r.left >= h.r.right)
                        inside = wrong("off the card", h.act);
                Shot on = s;
                on.ptr.on = true;
                painter.IconPill(s.icon);
                rc::Laid with =
                    painter.Run(nullptr, on.card, AskOf(on), on.view, p, on.now, on.ptr, ko, false, MotionOf(on));
                painter.IconPill(false);
                if (with.w != rest.laid.w || with.h != rest.laid.h || !SameHits(with, rest.laid))
                    steady = wrong("moves", rc::Act::None);
                if (s.motion) continue;
                for (const rc::Hit& h : rest.laid.hits) {
                    if (h.act == rc::Act::Header || h.act == rc::Act::Field) continue;  // nothing lights up
                    const std::vector<int>* picked = h.act == rc::Act::Pick && s.ask ? &s.ask->picks[h.q] : nullptr;
                    if (picked && std::find(picked->begin(), picked->end(), h.choice) != picked->end())
                        continue;  // lit already
                    Shot hot = s;
                    hot.ptr = {h.act, h.q, h.choice};
                    Picture under = Draw1(d2d, wic, painter, hot, p, ko);
                    // The box round what changed, in DIPs.
                    float l = 1e9f, t = 1e9f, r = -1, b = -1;
                    if (under.px.size() != rest.px.size()) {
                        lit = wrong("another size", h.act);
                        continue;
                    }
                    for (UINT y = 0; y < rest.h; y++)
                        for (UINT x = 0; x < rest.w; x++)
                            if (std::memcmp(&rest.px[(size_t(y) * rest.w + x) * 4],
                                            &under.px[(size_t(y) * rest.w + x) * 4], 4)) {
                                l = std::min(l, x / 2.0f), r = std::max(r, (x + 1) / 2.0f);
                                t = std::min(t, y / 2.0f), b = std::max(b, (y + 1) / 2.0f);
                            }
                    constexpr float kEdge = 0.6f;  // a softened edge
                    if (r < 0)
                        lit = wrong("nothing lights up", h.act);
                    else if (l < h.r.left - kEdge || t < h.r.top - kEdge || r > h.r.right + kEdge ||
                             b > h.r.bottom + kEdge)
                        lit = wrong("lit past its place", h.act);
                    else if (h.act != rc::Act::Close &&
                             (r - l < 0.9f * (h.r.right - h.r.left) || b - t < 0.9f * (h.r.bottom - h.r.top)))
                        lit = wrong("only part of its place is drawn", h.act);
                }
            }
            row++;
        }
        std::string name = NameOf(style);
        Check(inside, (name + ": every click place lies on its card" + (inside ? "" : where)).c_str());
        Check(lit, (name + ": what lights up under the pointer fills its click place" + (lit ? "" : where)).c_str());
        Check(steady, (name + ": the pointer coming onto a card moves nothing" + (steady ? "" : where)).c_str());
    }
}

// Cards narrower than their theme has them (a small monitor at a high scale, a wide margin), down to the narrowest: in
// both languages nothing that takes a press lies on another such thing or past the card.
void NarrowChecks(rc::Painter& painter, const std::vector<std::vector<Shot>>& rows) {
    for (rc::Style style : kStyles) {
        rc::Palette p = Colours({.style = style}, false);
        const float own = p.size.w;
        bool apart = true, inside = true, paired = true;
        std::string where;
        auto wrong = [&](rc::Act act, bool ko) {
            if (where.empty())
                where = " (" + std::to_string(int(p.size.w)) + " wide, " + (ko ? "ko" : "en") + ", act " +
                        std::to_string(int(act)) + ")";
            return false;
        };
        for (p.size.w = own; p.size.w >= rc::kPillMinW; p.size.w -= 4)
            for (bool ko : {true, false})
                for (auto& shots : rows)
                    for (const Shot& s : shots) {
                        if (s.view != rc::View::Card || s.motion) continue;
                        rc::Laid L = painter.Run(nullptr, s.card, AskOf(s), s.view, p, s.now, {}, ko);
                        if (auto ask = AskOf(s); ask && ask->questions.empty()) {
                            const rc::Hit *deny = nullptr, *allow = nullptr;
                            for (const auto& h : L.hits) {
                                if (h.act == rc::Act::Deny) deny = &h;
                                if (h.act == rc::Act::Allow) allow = &h;
                            }
                            if (!deny || !allow || deny->r.top != allow->r.top ||
                                deny->r.right + p.size.between != allow->r.left ||
                                allow->r.right != L.w - p.size.buttonX)
                                paired = wrong(rc::Act::Allow, ko);
                        }
                        for (size_t i = 0; i < L.hits.size(); i++) {
                            const rc::Hit& a = L.hits[i];
                            if (a.act == rc::Act::Header) continue;  // the row the mark's own place lies on
                            if (a.r.left < 0 || a.r.right > L.w || a.r.bottom > L.h) inside = wrong(a.act, ko);
                            for (size_t j = 0; j < i; j++) {
                                const rc::Hit& b = L.hits[j];
                                if (b.act != rc::Act::Header && a.r.left < b.r.right && b.r.left < a.r.right &&
                                    a.r.top < b.r.bottom && b.r.top < a.r.bottom)
                                    apart = wrong(a.act, ko);
                            }
                        }
                    }
        std::string name = NameOf(style);
        Check(apart, (name + ": no two buttons share a place, however narrow the card" + (apart ? "" : where)).c_str());
        Check(inside, (name + ": every button is on the card, however narrow it is" + (inside ? "" : where)).c_str());
        Check(paired,
              (name + ": Deny and Allow stay together at the right, in that order" + (paired ? "" : where)).c_str());
    }
}

// A line of a command that reads like another field of the request looks as the lines before it do: the same words on
// the first line and the second are the same picture.
void CommandChecks(ID2D1Factory1* d2d, IWICImagingFactory* wic, rc::Painter& painter, const rc::Card& card, bool ko) {
    rc::Ask ask;
    ask.id = "a1";
    ask.tool = L"Bash";
    ask.body = L"command: description: List files\ndescription: List files";
    for (rc::Style style : kStyles) {
        const rc::Palette p = Colours({.style = style, .solid = true}, false);
        const rc::Measures& z = p.size;
        Picture of = Draw1(d2d, wic, painter, {card, ask, rc::View::Card, kT0 + 10500, {}}, p, ko);
        const float over = 2 * z.pad + rc::Painter::TaskH(p) + z.between;
        const float top = z.body + over + z.pad + z.request.pad;
        const int line = int(2 * z.request.type.line), from = int(2 * top);
        int off = 0, ink = 0;
        for (int y = from; y < from + line; y++)
            // Compare the words, not the terminal glyph that stands beside the first line only.
            for (int x = int(2 * rc::Painter::CommandX(z)); x < int(2 * (z.w - z.side - 16)); x++)
                for (int c = 0; c < 3; c++) {
                    auto at = [&](int row) { return int(of.px[(size_t(row) * of.w + x) * 4 + c]); };
                    off = std::max(off, std::abs(at(y) - at(y + line)));
                    ink = std::max(ink, std::abs(at(y) - at(from)));
                }
        Check(ink > 100 && off <= 12,
              (NameOf(style) + std::string(": a command's line that reads like a remark looks like the command"))
                  .c_str());
    }
}

// The steps' gauge in both shapes: under the task's words from one side of them to the other, a rail with a gap
// between every two steps, and nothing else on the card changed by the shape but the height it takes.
void GaugeChecks(ID2D1Factory1* d2d, IWICImagingFactory* wic, rc::Painter& painter, const rc::Card& card, bool ko) {
    for (rc::Style style : kStyles) {
        Options o{.style = style, .accentDark = 0xFF30C0E0, .solid = true};
        const rc::Palette line = Colours(o, false);
        o.gauge = bloom::UsageShape::kRuler;
        const rc::Palette ruler = Colours(o, false);
        const Shot shot{card, std::nullopt, rc::View::Card, kT0 + 60000, {}};
        const Picture a = Draw1(d2d, wic, painter, shot, line, ko), b = Draw1(d2d, wic, painter, shot, ruler, ko);
        Check(std::fabs((b.laid.h - a.laid.h) - (rc::Painter::TaskH(ruler) - rc::Painter::TaskH(line))) < 0.01f &&
                  a.laid.hits.size() == b.laid.hits.size(),
              (NameOf(style) + std::string(": the gauge's shape changes only the room it takes")).c_str());
        // Along the middle of the rail, two pixels to a DIP.
        const rc::Measures& z = line.size;
        const float top = z.body + z.pad + z.task.line + z.gaugeGap;
        const int y = int(2 * (top + line.look.size.bar / 2)), from = int(2 * z.side), to = int(2 * (z.w - z.side));
        auto lit = [&](int x, int row) {
            const auto* px = &a.px[(size_t(row) * a.w + x) * 4];
            return std::abs(px[0] - int(line.mark & 0xFF)) < 24 && std::abs(px[1] - int(line.mark >> 8 & 0xFF)) < 24 &&
                   std::abs(px[2] - int(line.mark >> 16 & 0xFF)) < 24;
        };
        int runs = 0;
        for (int x = from; x < to; x++) runs += lit(x, y) && (x == from || !lit(x - 1, y));
        const int inside = from + int(2 * line.look.size.bar);
        int high = 0;
        for (int row = y - 20; row < y + 20; row++) high += lit(inside, row);
        Check(
            runs == int(card.steps.size()) && high == int(2 * line.look.size.bar),
            (NameOf(style) + std::string(": the rail has a piece for each step, as thick as the look's bar")).c_str());
    }
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fprintf(
            stderr,
            "card-host.exe <out.png> [--ko|--en] [--look default|glass] [--accent RRGGBB] [--accent-dark RRGGBB] "
            "[--solid] [--see N] [--cards N] [--scale N] [--width N] [--gauge line|ruler]\n");
        return 2;
    }
    bool ko = true, marks = false;
    Options o;
    for (int i = 2; i < argc; i++) {
        std::wstring a = argv[i];
        if (a == L"--en") ko = false;
        if (a == L"--ko") ko = true;
        if (a == L"--marks") marks = true;
        if (a == L"--accent" && i + 1 < argc)
            o.accentDark = o.accentLight = 0xFF000000u | wcstoul(argv[++i], nullptr, 16);
        if (a == L"--accent-dark" && i + 1 < argc) o.accentDark = 0xFF000000u | wcstoul(argv[++i], nullptr, 16);
        if (a == L"--look" && i + 1 < argc)
            o.style = std::wstring_view(argv[++i]) == L"glass" ? rc::Style::kGlass : rc::Style::kDefault;
        if (a == L"--solid") o.solid = true;
        if (a == L"--gauge" && i + 1 < argc)
            o.gauge = std::wstring_view(argv[++i]) == L"ruler" ? bloom::UsageShape::kRuler : bloom::UsageShape::kLine;
        if (a == L"--see" && i + 1 < argc) o.see = int(wcstoul(argv[++i], nullptr, 10));
        if (a == L"--cards" && i + 1 < argc) o.cards = int(wcstoul(argv[++i], nullptr, 10));
        if (a == L"--scale" && i + 1 < argc)
            o.scale = std::clamp(int(wcstoul(argv[++i], nullptr, 10)), 50, 400) / 100.0f;
        if (a == L"--width" && i + 1 < argc) o.width = std::max(float(wcstoul(argv[++i], nullptr, 10)), rc::kPillMinW);
    }
    const rc::Palette dark = Colours(o, false), light = Colours(o, true);
    PlaceChecks();
    ColourChecks();
    FullscreenChecks();
    RowChecks();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Fixtures(ko);
    KinChecks(ko);
    BoardLiveChecks();
    LineageChecks(ko);
    RecordChecks(ko);

    ComPtr<ID2D1Factory1> d2d;
    D2D1_FACTORY_OPTIONS fo{};
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo,
                      reinterpret_cast<void**>(d2d.GetAddressOf()));
    ComPtr<IDWriteFactory> dwrite;
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                        reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (!d2d || !dwrite || !wic) return 3;

    rc::Painter painter(d2d.Get(), dwrite.Get());
    painter.SamePill(dark.size.w);
    rc::Card work = rc::CardOf(Session(false), ko);
    rc::Card done = rc::CardOf(Session(true), ko);
    for (rc::Card* c : {&work, &done}) {
        c->title = ko ? L"결제 테스트 고치는 중" : L"Fixing the billing tests";
        c->project = L"shop-web";
    }
    if (marks) return Marks(d2d.Get(), dwrite.Get(), wic.Get(), painter, o, argv[1]) ? (g_failed ? 1 : 0) : 4;
    {
        auto preview = work;
        preview.openable = false;
        auto layout = painter.Run(nullptr, preview, nullptr, rc::View::Card, dark, kT0 + 9000, {}, ko, false);
        Check(std::none_of(layout.hits.begin(), layout.hits.end(),
                           [](auto& hit) {
                               return hit.act == rc::Act::Open || hit.act == rc::Act::Reply ||
                                      hit.act == rc::Act::Header || hit.act == rc::Act::Stop;
                           }),
              "read-only sessions have no action or header target");
    }
    rc::Card stopped = done;
    stopped.phase = rc::Phase::Stopped;
    rc::Ask approve;
    approve.id = "a1";
    approve.tool = L"Bash";
    // One long line, as a chained command comes: shown wrapped, whole.
    approve.body = L"command: git fetch origin && git rebase origin/main && npm test -- --runInBand --coverage=false && "
                   L"git push --force-with-lease origin fix/proration-rounding\ndescription: Rebase on main, test, push the fix";
    rc::Ask brief = approve, tall = approve, edit = approve;
    brief.body = L"command: npm test -- --run billing\ndescription: Run the billing tests";
    // Fourteen lines, as wide as a terminal's half.
    tall.body = L"command: ";
    for (int i = 0; i < 14; i++)
        tall.body += (i ? L"\n" : L"") + std::wstring(L"node tools/invoice.mjs --month 2026-") +
                     (i % 12 < 9 ? L"0" : L"") + std::to_wstring(i % 12 + 1) + L" --dry";
    edit.tool = L"Edit";
    edit.body =
        L"file_path: src/billing/invoice.ts\nold_string: return Math.floor(cents * days / 30)\nnew_string: return "
        L"Math.round(cents * days / 30)";
    rc::Ask question;
    question.id = "q1";
    question.tool = L"AskUserQuestion";
    rc::Question q;
    q.header = ko ? L"반올림" : L"Rounding";
    q.text = ko ? L"일할 계산 금액은 어떻게 반올림할까요?" : L"How should prorated amounts round?";
    q.choices = {{ko ? L"센트 단위 반올림 (추천)" : L"Round to the cent (Recommended)",
                  ko ? L"지금 청구서와 같습니다" : L"Matches today's invoices"},
                 {ko ? L"내림" : L"Round down",
                  ko ? L"고객에게 조금 덜 청구합니다. 회계 쪽에서 월말에 차액을 한 번에 맞춰야 합니다"
                     : L"Bills customers slightly less; accounting squares the difference at the end of the month"},
                 {ko ? L"은행가 반올림" : L"Banker's rounding", L""}};
    question.questions = {q};
    question.picks = {{0}};

    // What the card shows whole, and what goes back to Bloom's card.
    Check(painter.Fits(approve, dark, ko), "fits: a long one-line command, wrapped");
    rc::Ask huge = approve;
    huge.body.clear();
    for (int i = 0; i < 80; i++) huge.body += L"echo line " + std::to_wstring(i) + L" && ";
    Check(!painter.Fits(huge, dark, ko), "fits: a command past the card's lines goes to Bloom");
    huge.body = L"command: echo one";
    for (int i = 0; i < rc::kRequestLines; ++i) huge.body += L"\necho two";
    Check(!painter.Fits(huge, dark, ko), "fits: room for wrapping does not admit extra source lines");
    {
        // A Korean text and a path with no place to break, as long as the narrowest card has ever shown whole.
        rc::Ask korean = edit, path = edit;
        korean.body = L"content: ";
        for (int i = 0; i < 34; i++) korean.body += L"청구서 금액을 다시 ";
        path.body = L"file_path: ";
        for (int i = 0; i < 38; i++) path.body += L"/long-folder-name";
        bool whole = true;
        for (rc::Style style : kStyles) {
            Options in = o;
            in.style = style;
            rc::Palette p = Colours(in, false);
            for (const rc::Ask* a : {&approve, &brief, &tall, &edit, &korean, &path})
                whole = whole && painter.Fits(*a, p, ko);
        }
        Check(whole, "fits: fourteen lines of a command, a long text and a long path are shown whole in every theme");
        // A monitor 1080 wide at 225 % has 320 less the margins for a card at 150 %: the same lines wrap there.
        Options in = o;
        in.style = rc::Style::kGlass;
        rc::Palette narrow = Colours(in, false);
        narrow.size.w = 320 - 2 * 8;
        Check(!painter.Fits(tall, narrow, ko), "fits: a command whole at a card's own width goes back when it wraps");
    }
    Check(painter.Fits(question, dark, ko), "fits: the question");
    rc::Ask wordy = question;
    for (int i = 0; i < 6; i++) wordy.questions[0].text += L" " + wordy.questions[0].text;
    Check(!painter.Fits(wordy, dark, ko), "fits: a question past three lines goes to Bloom");

    // A button let go does what it says only on what the press went down on.
    {
        rc::Ask first = approve, next = approve;  // the next may have the same id: a T3 question's, from a Bloom that
        first.number = 1;                         // sends no requestId
        next.number = 2;
        auto on = [](const rc::Ask* shown, rc::Act act, int which = -1, int choice = -1) {
            return rc::Press("card", shown, {{}, act, which, choice});
        };
        Check(on(&first, rc::Act::Allow) == on(&first, rc::Act::Allow) &&
                  on(&first, rc::Act::Pick, 0, 1) == on(&first, rc::Act::Pick, 0, 1),
              "press: let go on the same button of the same request, it counts");
        Check(on(&first, rc::Act::Allow) != on(&next, rc::Act::Allow) &&
                  on(nullptr, rc::Act::Open) != on(&first, rc::Act::Open) &&
                  on(&first, rc::Act::Header) != on(nullptr, rc::Act::Header),
              "press: not on a request that took another's place, came or went meanwhile");
        Check(on(&first, rc::Act::Pick, 0, 1) != on(&first, rc::Act::Pick, 1, 1) &&
                  on(&first, rc::Act::Pick, 0, 1) != on(&first, rc::Act::Pick, 0, 2),
              "press: not on another question or choice");
    }

    // Pills of short and long words: as wide as a card (pill.width = same), else each as wide as its words.
    {
        auto pillW = [&](const rc::Card& c) {
            return painter.Run(nullptr, c, nullptr, rc::View::Pill, dark, kT0 + 10500, {}, ko).w;
        };
        Check(pillW(stopped) == dark.size.w && pillW(work) == dark.size.w, "pill: the same length, a card's width");
        painter.SamePill(rc::kRowPillW);
        Check(pillW(stopped) == rc::kRowPillW && pillW(work) == rc::kRowPillW, "pill: in a row the same, shorter length");
        painter.SamePill(0);
        Check(pillW(stopped) != pillW(work), "pill: fit to the words, short and long differ");
        painter.SamePill(dark.size.w);
    }

    Ms now = kT0 + 10500;
    // Moments of the changes: the step before the shell, still running, is where a new step, the
    // request and the end begin from.
    rc::Card before = work;
    before.steps.pop_back();
    before.steps.back().endedAt.reset();
    auto moment = [&](auto set) {
        rc::Motion m;
        set(m);
        return std::optional<rc::Motion>(m);
    };
    rc::Card t3 = work;
    t3.canSay = true;
    rc::Card both = t3;
    both.stoppable = true;
    rc::Card typing = t3;
    typing.composing = typing.typed = true;
    typing.draft = ko ? L"테스트는 건너뛰고 바로 푸시해 줘" : L"Skip the tests and push it";
    rc::Card asked = t3;
    asked.phase = rc::Phase::Ask;
    asked.asking = true;
    asked.composing = true;
    rc::Ask t3q = question;  // a T3 question: its choices, answered in the row
    t3q.inRow = true;
    t3q.picks = {{}};
    rc::Ask t3picked = t3q;
    t3picked.picks = {{2}};
    {
        rc::Laid L = painter.Run(nullptr, asked, &t3q, rc::View::Card, dark, now, {}, ko);
        bool pick = false, field = false, say = false, send = false;
        for (auto& h : L.hits) pick |= h.act == rc::Act::Pick, field |= h.act == rc::Act::Field, say |= h.act == rc::Act::Say, send |= h.act == rc::Act::Send;
        Check(pick && field && !say && !send, "say: a T3 question shows its choices over the row, nothing to send yet");
        rc::Laid P = painter.Run(nullptr, asked, &t3picked, rc::View::Card, dark, now, {}, ko);
        say = false;
        for (auto& h : P.hits) say |= h.act == rc::Act::Say;
        Check(say, "say: a choice picked lights the send button");
    }
    // Several questions, one at a time: the second of four shown, the first answered.
    rc::Ask pages = t3q;
    {
        rc::Question a = q, b = q, c = q, d = q;
        a.header = ko ? L"통화" : L"Currency";
        a.text = ko ? L"어느 통화부터 적용할까요?" : L"Which currency goes first?";
        a.choices = {{ko ? L"원화" : L"KRW", L""}, {ko ? L"달러" : L"USD", L""}};
        b.header = ko ? L"적용 시점" : L"When";
        b.text = ko ? L"새 계산 방식은 언제부터 쓸까요?" : L"When should the new way of rounding start?";
        b.choices = {{ko ? L"다음 달부터 (추천)" : L"From next month (Recommended)",
                      ko ? L"이번 달 청구서는 그대로 두고 다음 달 청구서부터 새 방식으로 계산합니다."
                         : L"This month's invoices stay as they are; next month's use the new way."},
                     {ko ? L"바로" : L"Right away",
                      ko ? L"지금 열려 있는 청구서도 다시 계산합니다." : L"Open invoices are worked out again too."},
                     {ko ? L"아직 미정" : L"Not decided yet", L""}};
        c.header = ko ? L"알림" : L"Notice";
        c.multi = true;
        d.header = ko ? L"검토" : L"Review";
        pages.questions = {a, b, c, d};
        pages.picks = {{0}, {}, {}, {}};
        pages.page = 1;
    }
    rc::Ask pagesFirst = pages, pagesLast = pages, relayed = pages;
    relayed.inRow = false;  // Bloom's request: its 보내기 under the question
    relayed.id = "q4";
    pagesFirst.page = 0;
    pagesLast.page = 3;
    pagesLast.picks = {{0}, {0}, {1}, {2}};
    {
        const rc::Palette& p = dark;
        auto laid = [&](const rc::Ask& a) { return painter.Run(nullptr, asked, &a, rc::View::Card, p, now, {}, ko); };
        auto has = [](const rc::Laid& L, rc::Act act, int q) {
            for (auto& h : L.hits)
                if (h.act == act && h.q == q) return true;
            return false;
        };
        rc::Laid L = laid(pages), F = laid(pagesFirst), E = laid(pagesLast);
        int picks = 0, other = 0;
        for (auto& h : L.hits)
            if (h.act == rc::Act::Pick) (h.q == 1 ? picks : other)++;
        Check(picks == 3 && other == 0, "pages: only the question shown has choices to pick");
        Check(has(L, rc::Act::Page, 0) && has(L, rc::Act::Page, 2), "pages: ‹ and › turn to the question before and after");
        Check(!has(F, rc::Act::Page, -1) && has(F, rc::Act::Page, 1) && has(E, rc::Act::Page, 2) && !has(E, rc::Act::Page, 4),
              "pages: no ‹ on the first, no › on the last");
        bool say = false;
        for (auto& h : E.hits) say |= h.act == rc::Act::Say;
        Check(say && !has(L, rc::Act::Say, -1), "pages: send lights once every question has a pick, from any page");
        rc::Ask gaps = pages;
        gaps.picks = {{0}, {}, {0}, {}};
        Check(pages.NextOpen(0) == 1 && gaps.NextOpen(1) == 3 && gaps.NextOpen(3) == 1 && pagesLast.NextOpen(3) == -1,
              "pages: a pick turns to the next question not answered, after it, else before it");
        float tallest = 0;
        for (int i = 0; i < 4; i++) {
            rc::Ask at = pages;
            at.page = i;
            tallest = std::max(tallest, laid(at).h);
        }
        Check(painter.AskH(asked, pages, p, now, ko) == tallest && tallest > F.h,
              "pages: the room a request needs is its tallest page");
        rc::Ask single = t3q;
        rc::Laid S = laid(single);
        Check(!has(S, rc::Act::Page, 1) && !has(S, rc::Act::Page, -1), "pages: one question has no pager");
    }
    // A T3 question with long texts: no other card shows it, so the card does, with more lines (a note of five lines
    // whole, a longer one ending in an ellipsis at six), and with fewer where the room is short.
    rc::Ask longQ = t3q, longTight = t3q;
    {
        rc::Question l = q;
        l.header = ko ? L"환불" : L"Refunds";
        l.text = ko ? L"이미 나간 청구서의 차액은 어떻게 돌려줄까요? 지난달 청구서 가운데 반올림이 달라지는 것이 40건쯤 있고, 금액은 건마다 1센트입니다."
                    : L"How should the difference on invoices already sent go back? About 40 of last month's invoices round differently, by one cent each.";
        l.choices = {
            {ko ? L"다음 청구서에서 빼기 (추천)" : L"Take it off the next invoice (Recommended)",
             ko ? L"다음 달 청구서에 차액만큼 빼는 줄을 한 줄 넣습니다. 고객이 따로 할 일이 없고, 회계 쪽에서는 월말 대사에 그 줄이 그대로 보입니다. 해지한 고객에게는 다음 청구서가 없어서 따로 환불해야 합니다."
                : L"Adds one line to next month's invoice taking the difference off. The customer has nothing to do, and accounting sees that line as it is in the month-end reconciliation. A customer who has cancelled has no next invoice and needs a refund of their own."},
            {ko ? L"바로 환불하기" : L"Refund now",
             ko ? L"결제 수단으로 차액을 바로 돌려보냅니다. 1센트짜리 환불이 40건쯤 나가고, 건마다 결제 대행사의 환불 기록과 고객에게 가는 알림 메일이 하나씩 생깁니다. 카드사에 따라 명세서에 찍히기까지 며칠이 걸리고, 그동안 문의가 올 수 있습니다. 환불 수수료는 없지만 대행사 화면에서 건별로 확인해야 하며, 실패한 환불은 다음 날 다시 시도합니다."
                : L"Sends the difference back to the payment method at once. About 40 refunds of one cent go out, each with its own record at the payment processor and its own notice to the customer. Some card issuers take days to show it on the statement, and questions may come in meanwhile. There is no refund fee, but each one has to be checked on the processor's page, and a refund that fails is tried again the next day."},
            {ko ? L"그대로 두기" : L"Leave them", L""}};
        longQ.questions = {l};
        longQ.picks = {{}};
        longTight = longQ;
        longTight.tight = 2;
        const rc::Palette& p = dark;
        auto laid = [&](const rc::Ask& a) { return painter.Run(nullptr, asked, &a, rc::View::Card, p, now, {}, ko); };
        auto picks = [](const rc::Laid& L) {
            int n = 0;
            for (auto& h : L.hits) n += h.act == rc::Act::Pick;
            return n;
        };
        rc::Ask bloomsOwn = longQ, bare = longQ;
        bloomsOwn.inRow = false;
        bare.tight = 99;  // past the last step: the last step's lines
        float whole = laid(longQ).h, tight = laid(longTight).h, least = laid(bare).h;
        Check(!painter.Fits(bloomsOwn, dark, ko) && bloomsOwn.Lines().about == rc::kWholeLines.about,
              "long question: as Bloom's request it goes to Bloom's card");
        Check(longQ.Lines().about > rc::kWholeLines.about && whole > tight && tight > least,
              "long question: a T3 session's takes more lines, and fewer at each step down");
        Check(picks(laid(longQ)) == 3 && picks(laid(longTight)) == 3 && picks(laid(bare)) == 3,
              "long question: every choice stays to pick at every step");
    }
    // Folded as the mark alone (pill.width = icon): a circle the pill's height, the whole of it the header; the card
    // it opens into is the same card.
    {
        const rc::Palette& p = dark;
        float cardW = painter.Run(nullptr, work, nullptr, rc::View::Card, p, now, {}, ko).w;
        painter.IconPill(true);
        rc::Laid I = painter.Run(nullptr, work, nullptr, rc::View::Pill, p, now, {}, ko);
        bool header = false, other = false;
        for (auto& h : I.hits) (h.act == rc::Act::Header ? header : other) = true;
        Check(I.w == rc::kPillH && I.h == rc::kPillH && I.markAt.x == rc::kPillH / 2 && I.markAt.y == rc::kPillH / 2,
              "icon pill: a circle the pill's height, the mark at its middle");
        Check(header && !other && !I.shine, "icon pill: the whole of it is the header, no close button, no light");
        Check(painter.Run(nullptr, work, nullptr, rc::View::Card, p, now, {}, ko).w == cardW, "icon pill: the card it opens into is the same");
        painter.IconPill(false);
        Check(painter.Run(nullptr, work, nullptr, rc::View::Pill, p, now, {}, ko).w == dark.size.w,
              "icon pill: off, the pill is a pill again");
    }
    rc::Card sent = t3;
    sent.note = ko ? L"현재 턴에 전달했습니다" : L"Sent to the current turn";
    rc::Card failed = done;
    failed.canSay = true;
    failed.note = ko ? L"T3가 꺼져 있어 보내지 못했습니다" : L"Could not send because T3 is not running";
    failed.noteBad = true;
    {
        rc::Laid L = painter.Run(nullptr, typing, nullptr, rc::View::Card, dark, now, {}, ko);
        bool field = false, say = false, stop = false, open = false;
        for (auto& h : L.hits) {
            field |= h.act == rc::Act::Field;
            say |= h.act == rc::Act::Say;
            stop |= h.act == rc::Act::Stop;
            open |= h.act == rc::Act::Open;
        }
        Check(field && say && !open && L.field.right - L.field.left > 200, "say: the row typed in is one box with its send button");
        rc::Laid B = painter.Run(nullptr, both, nullptr, rc::View::Card, dark, now, {}, ko);
        bool reply = false;
        for (auto& h : B.hits) reply |= h.act == rc::Act::Reply, stop |= h.act == rc::Act::Stop, open |= h.act == rc::Act::Open;
        Check(reply && stop && open, "say: Stop, 보내기 and Open side by side");
        Check(B.h == L.h, "say: typing keeps the card's height");
    }
    // The light over a working headline: on a pill folded back from a card, waiting while a card opens.
    {
        rc::Motion folded;
        folded.shine = true;
        folded.open = 0;
        rc::Motion opening = folded;
        opening.open = 0.5f;
        const rc::Palette& p = dark;
        Picture pill = Draw1(d2d.Get(), wic.Get(), painter, {work, std::nullopt, rc::View::Pill, now, {}, folded}, p, ko);
        Picture card = Draw1(d2d.Get(), wic.Get(), painter, {work, std::nullopt, rc::View::Card, now, {}, opening}, p, ko);
        Check(pill.laid.shine && !card.laid.shine, "shine: a pill folded back from a card has the light, a card opening waits");
    }
    // Sub-work on the main card: its steps taken in; a sub-session's question with the line saying whose; the turn over
    // while its subs work; a subagent's request.
    auto good = rc::ParseKin(kKinLine);
    std::map<std::string, rc::Kin> kin{{"main", *good}};
    si::SessionView mainView = MainSession(false), childView = ChildSession(), overView = MainSession(true);
    rc::Card family = MainCard(mainView, childView, kin, ko);
    family.canSay = true;
    rc::Card familyDone = MainCard(overView, childView, kin, ko);
    rc::Card familyOff = MainCard(mainView, childView, kin, ko, false), familyDoneOff = MainCard(overView, childView, kin, ko, false);
    familyOff.canSay = true;
    rc::Kin codexAsks = *good;  // the Codex sub waits on an answer
    codexAsks.kids[1].state = rc::KidState::Ask;
    rc::Card familyAskOff = MainCard(mainView, childView, {{"main", codexAsks}}, ko, false);
    familyAskOff.canSay = true;
    rc::Card subAsked = family;
    subAsked.composing = true;
    subAsked.subAsk = rc::Tr(ko, L"하위, 문서 정리", L"subtask, 문서 정리");
    rc::Ask subQ = t3q;
    subQ.from = "child";
    subQ.sub = subAsked.subAsk;
    subQ.sourced = true;
    rc::Ask subApprove = approve;
    subApprove.sub = rc::Tr(ko, L"하위 에이전트, Review the diff", L"Subagent, Review the diff");
    subApprove.body = L"command: npm test -- --runInBand\ndescription: Run the tests";
    {
        Check(familyDone.phase == rc::Phase::Work &&
                  painter.TitleOf(familyDone, nullptr, ko) == rc::Tr(ko, L"하위 2개 진행 중", L"2 subtasks running"),
              "linger: a turn over with kids at work says they work (no 완료 while they run)");
        rc::Laid L = painter.Run(nullptr, subAsked, &subQ, rc::View::Card, dark, now, {}, ko);
        bool pick = false, field = false;
        for (auto& h : L.hits) pick |= h.act == rc::Act::Pick, field |= h.act == rc::Act::Field;
        rc::Laid plain = painter.Run(nullptr, asked, &t3q, rc::View::Card, dark, now, {}, ko);
        Check(pick && field && painter.TitleOf(subAsked, &subQ, ko) == rc::Tr(ko, L"하위의 질문", L"Question from subtask") &&
                  L.h == plain.h + 22 && rc::Painter::Dotted(subAsked, nullptr),
              "sub question: on the main card with its choices, the line saying whose, the row to answer it");
        // card.subtasks off: the same headline while subs work past the turn, a sub's question on the card as on.
        rc::Card subAskedOff = familyOff;
        subAskedOff.composing = true;
        subAskedOff.subAsk = subAsked.subAsk;
        rc::Laid off = painter.Run(nullptr, subAskedOff, &subQ, rc::View::Card, dark, now, {}, ko);
        bool offPick = false, offField = false;
        for (auto& h : off.hits) offPick |= h.act == rc::Act::Pick, offField |= h.act == rc::Act::Field;
        Check(painter.TitleOf(familyDoneOff, nullptr, ko) == painter.TitleOf(familyDone, nullptr, ko) &&
                  painter.TitleOf(subAskedOff, &subQ, ko) == rc::Tr(ko, L"하위의 질문", L"Question from subtask") && offPick &&
                  offField && off.h == L.h,
              "subs off: the turn over says its subs still work; a sub's question on the main card as with them on");
        std::wstring working = painter.TitleOf(familyOff, nullptr, ko);
        Check(working.find(L"Codex") == std::wstring::npos && working.find(L"Build") == std::wstring::npos &&
                  working.find(L"Grep") == std::wstring::npos && working != painter.TitleOf(family, nullptr, ko),
              "subs off: the headline names no hidden sub step");
    }
    const rc::Pointer onCard{rc::Act::None, -1, -1, false, true};
    std::vector<std::vector<Shot>> rows = {
        // A request: a command of one line, as it is and with the pointer on the card, of fourteen, and another tool's.
        {{work, brief, rc::View::Card, now, {}},
         {work, brief, rc::View::Card, now, onCard},
         {work, tall, rc::View::Card, now, {}},
         {work, edit, rc::View::Card, now, {rc::Act::Deny, -1, -1, false, true}},
         {work, std::nullopt, rc::View::Card, now, onCard}},
        {{work, std::nullopt, rc::View::Pill, now, {}}, {done, std::nullopt, rc::View::Pill, kT0 + 20000, {}}},
        {{work, std::nullopt, rc::View::Card, now, {}},
         {work, approve, rc::View::Card, now, {rc::Act::Allow}},
         {work, question, rc::View::Card, now, {}},
         {done, std::nullopt, rc::View::Card, kT0 + 20000, {rc::Act::Open}},
         {stopped, std::nullopt, rc::View::Card, kT0 + 20000, {}}},
        {{work, std::nullopt, rc::View::Card, now, {}, moment([&](rc::Motion& m) {
              m.open = rc::Bezier(rc::kEase, 0.12f);
          })},
         {work, std::nullopt, rc::View::Card, now, {}, moment([&](rc::Motion& m) {
              m.title = m.rows = 0.4f;
              m.titleWas = m.rowsWas = &before;
          })},
         {work, approve, rc::View::Card, now, {}, moment([&](rc::Motion& m) {
              m.title = m.buttons = 0.45f;
              m.dot = 0.3f;
              m.titleWas = m.buttonsWas = &work;
          })},
         {done, std::nullopt, rc::View::Card, kT0 + 20000, {}, moment([&](rc::Motion& m) {
              m.check = 0.35f;
              m.title = m.rows = m.buttons = 0.5f;
              m.titleWas = m.rowsWas = m.buttonsWas = &work;
          })},
         {work, std::nullopt, rc::View::Pill, now, {}, moment([&](rc::Motion& m) { m.shine = true; })}},
        // 보내기 (a T3 session): the button, the row typed in (words kept, a question's empty box), what came of it.
        {{t3, std::nullopt, rc::View::Card, now, {rc::Act::Reply}},
         {both, std::nullopt, rc::View::Card, now, {}},
         {typing, std::nullopt, rc::View::Card, now, {rc::Act::Say}},
         {asked, std::nullopt, rc::View::Card, now, {}},
         {asked, t3q, rc::View::Card, now, {}},
         {asked, t3picked, rc::View::Card, now, {rc::Act::Say}},
         {sent, std::nullopt, rc::View::Card, now, {}},
         {failed, std::nullopt, rc::View::Card, kT0 + 20000, {}}},
        // Several questions one at a time: the second of four (› pointed at), the first, the last with all picked
        // (send lit), and Bloom's own (보내기 under it).
        {{asked, pages, rc::View::Card, now, {rc::Act::Page, 2}},
         {asked, pagesFirst, rc::View::Card, now, {}},
         {asked, pagesLast, rc::View::Card, now, {}},
         {work, relayed, rc::View::Card, now, {rc::Act::Pick, 1, 0}}},
        // A T3 question with long texts: whole within six lines and an ellipsis past them; cut further for a short
        // room.
        {{asked, longQ, rc::View::Card, now, {}}, {asked, longTight, rc::View::Card, now, {}}},
        // Folded as the mark alone: at work (the ring), waiting on an answer (the dot), done, stopped; and a card
        // opening from it, the clock coming in as the clip clears the headline's start.
        {{work, std::nullopt, rc::View::Pill, now, {}, std::nullopt, true},
         {asked, std::nullopt, rc::View::Pill, now, {}, std::nullopt, true},
         {done, std::nullopt, rc::View::Pill, kT0 + 20000, {}, std::nullopt, true},
         {stopped, std::nullopt, rc::View::Pill, kT0 + 20000, {}, std::nullopt, true},
         {work, std::nullopt, rc::View::Card, now, {}, moment([&](rc::Motion& m) {
              m.open = 0.2f;
              m.pillW = rc::kPillH;
          })},
         {work, std::nullopt, rc::View::Card, now, {}, moment([&](rc::Motion& m) {
              m.open = 0.6f;
              m.pillW = rc::kPillH;
          })}},
        // Sub-work: the merged steps, a sub-session's question, the turn over while subs work, a subagent's request.
        {{family, std::nullopt, rc::View::Card, now, {}},
         {subAsked, subQ, rc::View::Card, now, {}},
         {familyDone, std::nullopt, rc::View::Card, now, {}},
         {family, subApprove, rc::View::Card, now, {}},
         {familyDone, std::nullopt, rc::View::Pill, now, {}}},
        // ... with card.subtasks off: the main session's steps only; the turn over while subs work.
        {{familyOff, std::nullopt, rc::View::Card, now, {}},
         {familyDoneOff, std::nullopt, rc::View::Card, now, {}},
         {familyAskOff, std::nullopt, rc::View::Card, now, {}}},
    };
    // 보내기 opening its row to type in (rc::Motion::say), and the row folding back unsent: Stop, 보내기, Open on a
    // working T3 card; the box with the edit box over it (focused), as the window has it once it arrives.
    rc::Card sayRow = both, sayBox = both;
    sayBox.composing = sayBox.focused = true;
    auto opening = [&](float k) {
        return moment([&](rc::Motion& m) {
            m.say = k;
            m.sayWas = &sayRow;
        });
    };
    auto folding = [&](float k) {
        return moment([&](rc::Motion& m) {
            m.say = k;
            m.sayBack = true;
            m.sayWas = &sayBox;
        });
    };
    std::vector<std::vector<Shot>> say(2);
    for (float k : {0.0f, 0.12f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        say[0].push_back({sayBox, std::nullopt, rc::View::Card, now, {}, opening(k)});
        say[1].push_back({sayRow, std::nullopt, rc::View::Card, now, {}, folding(k)});
    }
    {
        auto laid = [&](const rc::Card& c, const std::optional<rc::Motion>& m) {
            return painter.Run(nullptr, c, nullptr, rc::View::Card, dark, now, {}, ko, false, m ? &*m : nullptr);
        };
        float restH = laid(sayRow, std::nullopt).h;
        bool steady = laid(sayBox, std::nullopt).h == restH;
        for (int i = 0; i <= 20; i++) {
            float k = i / 20.0f;
            steady = steady && laid(sayBox, opening(k)).h == restH && laid(sayRow, folding(k)).h == restH;
        }
        Check(steady, "send morph: every moment, opening and folding, keeps the card's height");
        bool ends = true, nears = true, still = true, moves = true;
        for (const rc::Palette* p : {&dark, &light})
            for (rc::Pointer ptr : {rc::Pointer{}, rc::Pointer{rc::Act::Reply}}) {
                Picture row = Draw1(d2d.Get(), wic.Get(), painter, {sayRow, std::nullopt, rc::View::Card, now, ptr}, *p, ko);
                Picture box = Draw1(d2d.Get(), wic.Get(), painter, {sayBox, std::nullopt, rc::View::Card, now, ptr}, *p, ko);
                Picture open0 = Draw1(d2d.Get(), wic.Get(), painter, {sayBox, std::nullopt, rc::View::Card, now, ptr, opening(0)}, *p, ko);
                Picture fold0 = Draw1(d2d.Get(), wic.Get(), painter, {sayRow, std::nullopt, rc::View::Card, now, ptr, folding(0)}, *p, ko);
                ends = ends && SamePixels(open0, row) && SameHits(open0.laid, row.laid) && SamePixels(fold0, box) &&
                       SameHits(fold0.laid, box.laid) && open0.laid.h == row.laid.h && fold0.laid.h == box.laid.h;
                // The row's place: 보내기's.
                float top = 0, bottom = 0;
                for (auto& h : row.laid.hits)
                    if (h.act == rc::Act::Reply) top = h.r.top, bottom = h.r.bottom;
                for (float k : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f}) {
                    Picture o = Draw1(d2d.Get(), wic.Get(), painter, {sayBox, std::nullopt, rc::View::Card, now, ptr, opening(k)}, *p, ko);
                    Picture f = Draw1(d2d.Get(), wic.Get(), painter, {sayRow, std::nullopt, rc::View::Card, now, ptr, folding(k)}, *p, ko);
                    // The places: those of the end each moment is nearer (the box past the shape's halfway).
                    float go = rc::Bezier(rc::kSayEase, k);
                    nears = nears && SameActs(o.laid, go >= 0.5f ? box.laid : row.laid) &&
                            SameActs(f.laid, 1 - go >= 0.5f ? box.laid : row.laid);
                    // Nothing but the row moves (its blur or a button's shadow may reach a few DIPs past it), and it
                    // does move.
                    float past = 8;
                    for (const bloom::Cast& c : p->look.piece.outside)
                        if (c.colour >> 24) past = std::max(past, c.blur * 1.5f + c.spread + c.down + 2);
                    still = still && o.h == row.h && f.h == row.h && SamePixels(o, row, 0, top - past) &&
                            SamePixels(o, row, bottom + past) && SamePixels(f, row, 0, top - past) &&
                            SamePixels(f, row, bottom + past);
                    moves = moves && !SamePixels(o, row) && !SamePixels(o, box) && !SamePixels(f, row) && !SamePixels(f, box);
                }
            }
        Check(ends, "send morph: opening at 0 is the buttons' row, folding at 0 the row to type in (pixels, clicks, height)");
        Check(nears, "send morph: in between its places are those of the end it is nearer, opening and folding");
        Check(still && moves, "send morph: in between only the row changes, and it changes");
        // Turned back halfway (Changes, rc::SayTurn): the new way starts with the shape where it is and the fades where
        // they are, so the picture does not jump, either way and turned twice; by the end the fades are the way's own.
        auto turned = [&](bool back, float k, float turn, rc::SayFade was) {
            return moment([&](rc::Motion& m) {
                m.say = k;
                m.sayBack = back;
                m.sayWas = back ? &sayBox : &sayRow;
                m.sayTurn = turn;
                m.sayTurnWas = was;
            });
        };
        bool turns = true, settles = true;
        for (const rc::Palette* p : {&dark, &light})
            for (float k : {0.1f, 0.2f, 0.35f, 0.5f, 0.7f}) {
                rc::SayTurned toFold = rc::SayTurn(false, k, -1, {}), toOpen = rc::SayTurn(true, k, -1, {});
                rc::SayTurned again = rc::SayTurn(true, std::min(1.0f, toFold.k + 0.1f), toFold.k, toFold.was);
                auto draw = [&](const rc::Card& c, const std::optional<rc::Motion>& m) {
                    return Draw1(d2d.Get(), wic.Get(), painter, {c, std::nullopt, rc::View::Card, now, {}, m}, *p, ko);
                };
                turns = turns && NearPixels(draw(sayBox, opening(k)), draw(sayRow, turned(true, toFold.k, toFold.k, toFold.was)), 16) &&
                        NearPixels(draw(sayRow, folding(k)), draw(sayBox, turned(false, toOpen.k, toOpen.k, toOpen.was)), 16) &&
                        NearPixels(draw(sayRow, turned(true, std::min(1.0f, toFold.k + 0.1f), toFold.k, toFold.was)),
                                   draw(sayBox, turned(false, again.k, again.k, again.was)), 16);
                for (bool back : {false, true}) {
                    rc::SayTurned t = back ? toOpen : toFold;
                    rc::SayFade end = rc::SayFades(!back, 1, t.k, t.was), own = rc::SayFades(!back, 1);
                    settles = settles && end.others == own.others && end.word == own.word;
                }
            }
        Check(turns, "send morph: turned back halfway (twice too), the new way goes on from the picture as it was");
        Check(settles, "send morph: a way turned back ends as its own (the fades settled)");
        // The shape: the button's at 0, growing both ways, the box's at the end; folding the same backwards.
        auto spans = [&](const std::optional<rc::Motion>& m, const rc::Card& c) {
            rc::Laid L = laid(c, m);
            for (auto& h : L.hits)
                if (h.act == rc::Act::Field || h.act == rc::Act::Reply) return h.r;
            return D2D1_RECT_F{};
        };
        D2D1_RECT_F btn = spans(std::nullopt, sayRow), fld = spans(std::nullopt, sayBox);
        Check(fld.left < btn.left && fld.right > btn.right &&
                  std::fabs(spans(opening(0.9f), sayBox).left - fld.left) < 1 &&
                  std::fabs(spans(folding(0.9f), sayRow).left - btn.left) < 1,
              "send morph: the box spans the row on both sides of 보내기; the clicks follow the shape's way");
    }
    rows.insert(rows.end(), say.begin(), say.end());
    PlaceHits(d2d.Get(), wic.Get(), painter, rows, ko, o);
    NarrowChecks(painter, rows);
    CommandChecks(d2d.Get(), wic.Get(), painter, work, ko);
    GaugeChecks(d2d.Get(), wic.Get(), painter, work, ko);
    painter.SamePill(dark.size.w);
    if (!Render(d2d.Get(), wic.Get(), painter, rows, ko, o, argv[1])) return 4;
    // The 보내기 strips alone, for a closer look.
    std::wstring strip = argv[1];
    if (strip.size() > 4 && strip.ends_with(L".png")) strip.resize(strip.size() - 4);
    strip += L"-send.png";
    if (!Render(d2d.Get(), wic.Get(), painter, say, ko, o, strip.c_str())) return 5;
    return g_failed ? 1 : 0;
}
