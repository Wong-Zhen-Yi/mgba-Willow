"""Click commands and interactive shell for mGBA-Willow."""

from dataclasses import dataclass
from functools import wraps
import json
from pathlib import Path
import shlex
import sys
from typing import Any, Callable
from uuid import UUID

import click
from mgba_willow.bridge import WillowError

from cli_anything.mgba_willow import __version__
from cli_anything.mgba_willow.core import preview as previews
from cli_anything.mgba_willow.utils import mgba_willow_backend as backend
from cli_anything.mgba_willow.utils.repl_skin import ReplSkin


@dataclass(frozen=True)
class Options:
    """Connection and output options shared by command groups."""

    use_json: bool
    session: UUID | None
    session_dir: Path | None
    output_root: Path
    connection: backend.Connection | None = None

    def session_id(self) -> str:
        if self.session is None:
            raise WillowError("Specify --session ID. Use 'session list' to find a Qt window.")
        return str(self.session)

    def emit(self, result: dict[str, Any]) -> None:
        click.echo(json.dumps(result, indent=None if self.use_json else 2, ensure_ascii=False))


def handle_error(function: Callable) -> Callable:
    """Translate backend and local I/O errors into Click errors."""
    @wraps(function)
    def wrapped(*args: Any, **kwargs: Any) -> Any:
        try:
            return function(*args, **kwargs)
        except (WillowError, OSError, ValueError, TimeoutError) as error:
            raise click.ClickException(str(error) or type(error).__name__) from error

    return wrapped


@click.group(invoke_without_command=True)
@click.version_option(__version__)
@click.option("--json", "use_json", is_flag=True, help="Emit one JSON object per result.")
@click.option("--session", type=click.UUID, envvar="MGBA_WILLOW_SESSION_ID", help="Qt window UUID.")
@click.option("--session-dir", type=click.Path(file_okay=False, path_type=Path),
              envvar="MGBA_WILLOW_SESSION_DIR", help="Override the bridge descriptor directory.")
@click.option("--output-root", type=click.Path(file_okay=False, path_type=Path),
              default=lambda: Path.home() / ".cli-anything" / "previews",
              help="Parent directory for preview bundles.")
@click.pass_context
def cli(
    ctx: click.Context, use_json: bool, session: UUID | None,
    session_dir: Path | None, output_root: Path,
) -> None:
    """Inspect and control a local mGBA-Willow Qt game."""
    ctx.obj = Options(use_json, session, session_dir, output_root, ctx.obj)
    if ctx.invoked_subcommand is None:
        ctx.invoke(repl)


@cli.group()
def session() -> None:
    """Discover local Qt windows."""


@session.command("list")
@click.pass_obj
@handle_error
def list_sessions(options: Options) -> None:
    """List active windows without joining gameplay control."""
    options.emit(backend.call("list_sessions", {}, None, options.session_dir))


@cli.group()
def game() -> None:
    """Inspect or act on the selected game."""


@game.command("tools")
@click.argument("tool", type=click.Choice(sorted(backend.GAME_TOOLS)), required=False)
@click.pass_obj
def tools(options: Options, tool: str | None) -> None:
    """List callable tools or show a tool's argument schema."""
    options.emit(backend.GAME_TOOLS[tool] if tool else {"tools": sorted(backend.GAME_TOOLS)})


@game.command("call")
@click.argument("tool", type=click.Choice(sorted(backend.GAME_TOOLS)))
@click.argument("arguments", default="{}")
@click.pass_obj
@handle_error
def call_tool(options: Options, tool: str, arguments: str) -> None:
    """Run TOOL with an optional JSON object of ARGUMENTS."""
    payload = json.loads(arguments)
    if not isinstance(payload, dict):
        raise click.BadParameter("must be a JSON object", param_hint="ARGUMENTS")
    if payload.get("compact") is False and isinstance(payload.get("full_state", True), bool):
        # Each command must return a self-contained result across IPC connections.
        payload["full_state"] = True
    call = options.connection.call if options.connection is not None else backend.call
    options.emit(call(tool, payload, options.session_id(), options.session_dir))


@cli.group()
def preview() -> None:
    """Capture or locate native framebuffer previews."""


@preview.command()
@click.pass_obj
def recipes(options: Options) -> None:
    """List available preview recipes."""
    options.emit({"recipes": [{"name": previews.RECIPE, "description": "Native PNG framebuffer"}]})


@preview.command()
@click.option("--recipe", type=click.Choice([previews.RECIPE]), default=previews.RECIPE)
@click.pass_obj
@handle_error
def capture(options: Options, recipe: str) -> None:
    """Publish a fresh preview bundle."""
    session_id = options.session_id()
    frame = backend.call("observe", {"screenshot": True, "full_state": True},
                         session_id, options.session_dir)
    options.emit(previews.capture(frame, session_id, options.output_root / session_id))


@preview.command()
@click.pass_obj
@handle_error
def latest(options: Options) -> None:
    """Read the last bundle for this session without contacting Qt."""
    options.emit(previews.latest(options.output_root / options.session_id()))


@cli.command()
@click.pass_obj
def repl(options: Options) -> None:
    """Run commands interactively or read them from stdin."""
    skin = None
    prompt = None
    if sys.stdin.isatty() and not options.use_json:
        skin = ReplSkin("mgba-willow", version=__version__, persistent_history=False)
        skin.print_banner()
        prompt = skin.create_prompt_session()

    inherited = ["--output-root", str(options.output_root)]
    if options.use_json:
        inherited.append("--json")
    if options.session:
        inherited.extend(["--session", str(options.session)])
    if options.session_dir:
        inherited.extend(["--session-dir", str(options.session_dir)])
    with backend.Connection() as connection:
        while True:
            try:
                line = skin.get_input(prompt) if skin is not None else input()
                args = shlex.split(line)
                if not args:
                    continue
                if args in (["exit"], ["quit"]):
                    break
                if args == ["help"]:
                    args = ["--help"]
                cli.main(args=[*inherited, *args], obj=connection, standalone_mode=False)
            except EOFError:
                break
            except (click.Abort, KeyboardInterrupt):
                click.echo("Interrupted. Inspect the game before sending another action.", err=True)
            except click.ClickException as error:
                error.show()
            except ValueError as error:
                click.echo(f"Error: {error}", err=True)

    if skin is not None:
        skin.print_goodbye()


def main() -> None:
    """Run the installed console entry point."""
    cli()
