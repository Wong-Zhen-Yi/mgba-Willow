# CLI-Anything for mGBA-Willow

Discover local Qt windows, inspect running games, send Willow actions, work
with named checkpoints, and export native screenshots. The CLI uses the
checkout's Python controller and the same gameplay policy as its MCP server.

## Install and run

From the checkout root, create a Python 3.11 or later virtual environment.
Activate it with `source agent-harness/.venv/bin/activate` on Linux or macOS, or
`agent-harness\.venv\Scripts\Activate.ps1` in PowerShell.

```sh
python -m venv agent-harness/.venv
python -m pip install -e ./tools/python-controller -e ./agent-harness
```

Run the install command **after** activating the environment. Open a ROM in
this checkout's Qt build and keep **AI → MCP Enabled** on. The Linux and
Windows double-click launchers open that build.

```sh
cli-anything-mgba-willow --json session list
cli-anything-mgba-willow --session SESSION_UUID --json game call observe '{"full_state":true,"screenshot":false}'
cli-anything-mgba-willow --session SESSION_UUID
```

With no subcommand, the CLI starts the REPL. Type `help` for commands and
`quit` to exit. When stdin is piped, it reads one command per line.
`python -m cli_anything.mgba_willow` is equivalent to the console command.
The JSON argument examples use POSIX shell quoting.

## Commands

| Command | Use |
| --- | --- |
| `session list` | Show Qt window IDs, game titles and readiness |
| `game tools [TOOL]` | List tools or show the selected tool's input schema |
| `game call TOOL [JSON]` | Call a tool with a JSON argument object, defaulting to `{}` |
| `preview recipes` | List the native framebuffer recipe |
| `preview capture [--recipe frame]` | Capture a fresh native frame as a preview bundle |
| `preview latest` | Read the last bundle for the selected window from disk |
| `repl` | Start the command shell explicitly |

| Global option | Default |
| --- | --- |
| `--session UUID` | `MGBA_WILLOW_SESSION_ID`, otherwise required for game calls and previews |
| `--session-dir PATH` | `MGBA_WILLOW_SESSION_DIR`, otherwise the controller's local descriptor directory |
| `--output-root PATH` | `~/.cli-anything/previews` |
| `--json` | Compact single-line JSON on success. Without it, JSON is indented |
| `--version`, `--help` | Print version or help and exit |

Errors go to stderr with a nonzero status for one-shot commands. The REPL
keeps the selected game connection open across game calls until you exit or
select another window. Ctrl+C interrupts the current command and returns to
the prompt. Inspect the game before sending another action after an interrupt.
Request `full_state:true` for complete state. If you specify `compact:false`,
the CLI requests full state so the response is independent of previous calls.

```sh
cli-anything-mgba-willow --json game tools press
cli-anything-mgba-willow --session SESSION_UUID --json game call press '{"button":"A","screenshot":false}'
cli-anything-mgba-willow --session SESSION_UUID --json game call save_checkpoint '{"name":"my-checkpoint"}'
cli-anything-mgba-willow --session SESSION_UUID --json game call load_checkpoint '{"name":"my-checkpoint"}'
```

Use one action and inspect its result at each decision point. The game
continues between commands. Checkpoints belong to the emulator and restoring
one can restore saved data. Use in-game saves for durable progress. See
[Willow gameplay guidance](../../../doc/willow-control.md).

## Preview bundles

```sh
cli-anything-mgba-willow --session SESSION_UUID --json preview capture
cli-hub previews inspect BUNDLE_DIR
cli-anything-mgba-willow --session SESSION_UUID --json preview latest
```

Use the returned `_bundle_dir` as `BUNDLE_DIR`. The capture contains a native
PNG with the `hero` role and a summary with the frame and state. Only
`atomic:true` certifies frame alignment. Each capture writes a fresh bundle
under the selected session ID. `cli-hub` is an optional read-only viewer.
The harness implements static previews.

## Local verification

In the isolated environment, install `pytest` and `Pillow`. On Linux, run
the installed-command suite with networking isolated and point it at your
local Qt build.

```sh
python -m pip install pytest Pillow
MGBA_WILLOW_QT="$PWD/build-auto-linux/qt/mgba-qt" CLI_ANYTHING_FORCE_INSTALLED=1 \
  unshare -Urn python -m pytest agent-harness/cli_anything/mgba_willow/tests -v -s
```

The suite starts a disposable offscreen Qt instance and copies a bundled
Mooneye GB fixture. Windows and macOS were outside this verification run.

The CLI operates a running Qt session. ROM loading, library management and game
speed configuration use the existing app and MCP workflows.
