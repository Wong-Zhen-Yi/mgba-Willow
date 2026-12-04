"""Exercise command validation and the controller lifecycle without Qt."""

import json
from pathlib import Path
from types import SimpleNamespace
from uuid import uuid4

from click.testing import CliRunner
import pytest
from mgba_willow.bridge import WillowError
from mgba_willow.controller import WillowController

from cli_anything.mgba_willow.core import preview
from cli_anything.mgba_willow.mgba_willow_cli import cli
from cli_anything.mgba_willow.utils import mgba_willow_backend as backend


@pytest.mark.parametrize("arguments, message", [
    (["game", "call", "observe"], "Specify --session ID"),
    (["game", "call", "observe", "[]"], "must be a JSON object"),
    (["game", "call", "observe", "{"], "Expecting property name"),
    (["game", "call", "connect"], "Invalid value"),
    (["--session", "../bad", "preview", "latest"], "valid UUID"),
])
def test_rejects_invalid_invocation(arguments: list[str], message: str) -> None:
    result = CliRunner().invoke(cli, arguments, env={"MGBA_WILLOW_SESSION_ID": ""})
    assert result.exit_code != 0
    assert message in result.output


@pytest.mark.parametrize("png, error", [(None, WillowError), ("AAAA", WillowError),
                                        ("broken?", ValueError)])
def test_rejects_missing_or_invalid_png(tmp_path: Path, png: str | None, error: type) -> None:
    with pytest.raises(error):
        preview.capture({"png": png}, "test", tmp_path)
    assert not list(tmp_path.iterdir())


def test_latest_without_a_bundle(tmp_path: Path) -> None:
    with pytest.raises(WillowError, match="No frame preview"):
        preview.latest(tmp_path)


def test_press_primes_policy_and_releases_connection(monkeypatch: pytest.MonkeyPatch) -> None:
    calls = []

    class TestController:
        def __init__(self, *, session_dir: Path) -> None:
            calls.append(session_dir)
            self.bridge = None
            self.state = SimpleNamespace(previous=None)

        async def aclose(self) -> None:
            calls.append("closed")

        async def connect(self, session: str) -> None:
            calls.append(session)

        async def get_game_state(self, *, screenshot: bool) -> None:
            calls.append(("state", screenshot))

        async def call_tool(self, name: str, arguments: dict) -> None:
            calls.append((name, arguments))
            raise WillowError("Test error")

    monkeypatch.setattr(backend, "WillowController", TestController)
    with pytest.raises(WillowError, match="Test error"):
        backend.call("press", {"button": "A"}, "fixture", Path("test-sessions"))
    assert calls == [
        Path("test-sessions"), "fixture", ("state", False), ("press", {"button": "A"}), "closed",
    ]


@pytest.mark.parametrize("repl", [False, True])
def test_observe_reports_events_since_last_visible_response(
    monkeypatch: pytest.MonkeyPatch, repl: bool
) -> None:
    observed = 0
    connections = 0
    first = {"type": "save_confirmed", "frame": 1}
    second = {"type": "message", "frame": 3, "text": "Saved the game"}

    async def dispatch(controller, name, arguments):
        nonlocal connections, observed
        if name == "connect":
            connections += 1
            frame = observed * 2 + 1
        else:
            assert name == "observe"
            observed += 1
            frame = observed * 2
        return {"game_state": {
            "frame": frame, "supported": True, "available": True,
            "interaction": "overworld", "menu": {"kind": "none"},
            "recent_events": [first, second] if frame >= 3 else [first],
        }}

    monkeypatch.setattr(WillowController, "_dispatch", dispatch)
    common = ["--json", "--session", str(uuid4())]
    command = 'game call observe \'{"screenshot":false}\''
    if repl:
        result = CliRunner().invoke(cli, common, input=f"{command}\n{command}\nquit\n")
    else:
        result = CliRunner().invoke(cli, [*common, "game", "call", "observe", '{"screenshot":false}'])
    assert result.exit_code == 0, result.output
    events = [json.loads(line)["new_events"] for line in result.output.splitlines()]
    assert events == ([[first], [second]] if repl else [[first]])
    assert connections == 1


def test_repl_continues_after_interrupting_a_command(monkeypatch: pytest.MonkeyPatch) -> None:
    async def interrupted(controller, name, arguments):
        raise KeyboardInterrupt

    monkeypatch.setattr(WillowController, "_dispatch", interrupted)
    result = CliRunner().invoke(
        cli, ["--json", "--session", str(uuid4())],
        input="game call observe\npreview recipes\nquit\n",
    )
    assert result.exit_code == 0
    assert '"recipes"' in result.stdout


def test_repl_reconnects_after_bridge_eof(monkeypatch: pytest.MonkeyPatch) -> None:
    connections = 0

    async def dispatch(controller, name, arguments):
        nonlocal connections
        if name == "connect":
            connections += 1
            controller.bridge = SimpleNamespace(
                writer=SimpleNamespace(is_closing=lambda: False),
                reader=SimpleNamespace(at_eof=lambda: True),
            )
            return {}
        assert name == "observe"
        return {"connection": connections}

    async def close(controller):
        controller.bridge = None

    monkeypatch.setattr(WillowController, "_dispatch", dispatch)
    monkeypatch.setattr(WillowController, "aclose", close)
    result = CliRunner().invoke(
        cli, ["--json", "--session", str(uuid4())],
        input="game call observe\ngame call observe\nquit\n",
    )
    assert result.exit_code == 0, result.output
    assert list(map(json.loads, result.stdout.splitlines())) == [{"connection": 1}, {"connection": 2}]
