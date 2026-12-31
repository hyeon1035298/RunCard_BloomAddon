# Task Cards (Bloom add-on)

While Claude Code, Codex or omp sessions work, a small pill shows for each one on a side of the screen with what
it is doing and how long it has taken. Point at a pill and it opens where it is into a card: the
model, the step it is on, a bar of the steps, the last five steps and how long each took. The
design follows the run-status card shared by @eliakuratli; colours and type are
[Bloom](https://github.com/hyeon1035298/Bloom)'s.

- Open, stop or message a Codex or omp thread when Bloom can control it through T3 Code.
  Other Codex and omp sessions are read-only.
- Claude Code permission requests and questions open the card by themselves: allow, deny or pick an
  answer right there. "In terminal" has Bloom bring the session's window forward. This goes
  through the approval hook Bloom already uses, so nothing is installed into Claude Code.
- A finished turn stays for a while as "Done in 13s, 6 files changed", then goes. Right-click
  closes it at once.
- Pick a monitor (the main one or a Windows display number) and one of eight places (the four
  corners, top and bottom centre, left and right middle). Several sessions stack from that place
  in the order they came, and the others move smoothly as one opens or folds; the middle places
  spread evenly up and down.
- When both versions support display checks, Bloom skips a Claude Code or Codex notice only when a card
  shows that task and its current state. If it cannot show the task or stops responding, Bloom
  uses your notification settings. Older versions keep Codex notices. Usage notices are unchanged.
- It reads local Claude Code, Codex and omp records and uses no tokens. It shows tool names, the last part
  of a file path, a web address's host and the short descriptions the model writes; no message
  text. Nothing is sent anywhere (it talks to Bloom only, on this PC).
- With a full-screen app in front it hides, and requests that come meanwhile go to Bloom's card.

## Settings (in Bloom)

| | |
|---|---|
| Monitor for cards | main, display 1–4 |
| Card position | eight places (top right) |
| Card stacking direction | stacked, in a row |
| Margin | 0–200 (16) |
| Size | 80–150% (100%) |
| When to expand cards | when pointed at, always |
| Keep a finished card | 0–600 s (20) |
| Answer approvals and questions on the card | on |
| Show sub-task work | off |
| Theme | Windows taskbar theme, dark, light |
| Pill length | same length, fit the words, icon only |

Answering on the card needs a Bloom with the run-card link (the version after 1.4.3). With an
older Bloom the cards still show and approvals come as Bloom's cards.

## Build

`bash build.sh` with PillTaskbar_BloomAddon's add-on tools next to this folder (or `PILL_ROOT`).
It writes `build/addon`:
`RunCardHost.exe`, `RunCardRuntime.dll`, `RunCard.dll`, `addon.json`, `settings.schema.json` and
the license notices.

Tests: `bash tools/build-card-host.sh` (the cards drawn to PNG, model checks),
`bash tools/build-press-check.sh` (what a press on a card is for, without a window) and
`bash tools/build-run-host.sh`, a program that runs the runtime and the mod outside explorer with
a stand-in Bloom that checks answers to approvals and questions.

## License

GPL-3.0-only. Sources and credits are in `THIRD_PARTY.md`.
