---
name: cli-anything-mgba-willow
description: Inspect and control a local mGBA-Willow game through its Qt bridge. Use for emulator state, Willow gameplay actions, named checkpoints, and native framebuffer previews.
---

# CLI-Anything for mGBA-Willow

Use Python 3.11 or newer. Activate an isolated environment and install both
packages from the mGBA-Willow checkout.

```sh
python -m pip install -e ./tools/python-controller -e ./agent-harness
```

Open the intended ROM in the Qt app and enable **AI → MCP Enabled**.
Discover windows before selecting a session.

```sh
cli-anything-mgba-willow --json session list
cli-anything-mgba-willow --json game tools observe
cli-anything-mgba-willow --session SESSION_UUID --json game call observe '{"screenshot":false,"full_state":true}'
```

- `session list` discovers windows and shows whether the game has started.
- `game tools [TOOL]` lists tools or returns a tool's argument schema.
- `game call TOOL [JSON]` invokes a tool using the selected window. Use
  `--session UUID` or `MGBA_WILLOW_SESSION_ID` to select it explicitly.
- `repl` or an invocation without a command opens the shell. Without a
  terminal, stdin supplies one command per line.

Use `--json` before the command to parse results on stdout. One-shot
failures return a nonzero status and a message on stderr. The REPL keeps its
game connection open across calls. Request `full_state:true` for complete
observations. After interrupting a command, inspect the game before acting.
Inspect after one action at a decision point. A timeout can occur after an
input reached the emulator. Observe again before sending another action.
Checkpoints may restore saved data. Use in-game saves for durable progress.

## Native previews

```sh
cli-anything-mgba-willow --session SESSION_UUID --json preview capture --recipe frame
cli-hub previews inspect BUNDLE_DIR
cli-anything-mgba-willow --session SESSION_UUID --json preview latest
```

Use the returned `_bundle_dir` as `BUNDLE_DIR`. This static recipe publishes
the Qt bridge's PNG as a `hero` artifact. Read the summary's `atomic` field
before treating the state and image as aligned. `preview recipes` lists
available recipes. `preview latest` reads disk without opening a bridge
connection. `cli-hub` is an optional read-only bundle viewer.