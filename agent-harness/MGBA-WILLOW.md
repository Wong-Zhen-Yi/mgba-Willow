# mGBA-Willow harness design

The Qt frontend owns ROM selection, emulator lifetime, input arbitration and
native frame capture. Its local IPC bridge is consumed through the repository's
`mgba-willow-controller` package, which applies the same schemas and gameplay
policy as the Python MCP server. The harness shares that policy directly.

| Operation | CLI | Backend |
| --- | --- | --- |
| Find windows | `session list` | `list_sessions` |
| Inspect state or issue an action | `game call TOOL [JSON]` | Controller tool contract |
| Discover accepted arguments | `game tools [TOOL]` | Controller tool contract |
| Save or restore emulator state | `game call save_checkpoint/load_checkpoint` | Named Willow checkpoints |
| Export a preview | `preview capture` | Native PNG from `observe` |
| Read the last export | `preview latest` | Local bundle manifest |

One-shot and REPL commands select an explicit window ID. The REPL keeps its
game controller across commands to preserve the event history. One-shot
commands release their connection when they finish. Qt persists checkpoints
and owns the running game state. The harness has no project file or generic
undo history. Checkpoint restore can also restore saved data, so it is an
explicit operation. The running game can advance between commands.

Still previews record fresh native pixels and frame metadata. They require an
active Qt ROM session. State and image alignment follows Willow's `atomic`
flag. The harness supports static capture and lookup. ROM loading and library
management use the existing frontend.
