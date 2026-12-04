"""Run the installed CLI against a disposable mGBA-Willow Qt process."""

import json
import os
from pathlib import Path
from uuid import uuid4
import shutil
import subprocess
import sys
import tempfile
import time

from PIL import Image


REPO = Path(__file__).resolve().parents[4]
FIXTURE = REPO / "cinema/gb/mooneye-gb/acceptance/add_sp_e_timing/test.gb"


def _resolve_cli(name: str) -> list[str]:
    """Prefer the installed command and require it in release verification."""
    path = shutil.which(name)
    if path:
        print(f"[_resolve_cli] Using installed command: {path}")
        return [path]
    if os.environ.get("CLI_ANYTHING_FORCE_INSTALLED") == "1":
        raise RuntimeError(f"Install {name} in the test environment first.")
    return [sys.executable, "-m", "cli_anything.mgba_willow"]


class TestCLISubprocess:
    CLI_BASE = _resolve_cli("cli-anything-mgba-willow")

    def _run(self, *arguments: str, **kwargs: object) -> subprocess.CompletedProcess:
        return subprocess.run(
            [*self.CLI_BASE, *arguments], capture_output=True, text=True,
            check=True, timeout=45, **kwargs,
        )

    def test_help_and_default_repl(self) -> None:
        assert "Inspect and control" in self._run("--help").stdout
        result = self._run("--json", input="game tools press\npreview recipes\nexit\n")
        tool, recipes = map(json.loads, result.stdout.splitlines())
        assert tool["name"] == "press"
        assert recipes["recipes"][0]["name"] == "frame"
        assert result.stderr == ""

    def test_native_checkpoint_and_preview(self, tmp_path: Path) -> None:
        executable = Path(os.environ["MGBA_WILLOW_QT"]).resolve()
        assert executable.is_file(), f"Build mGBA-Willow Qt first. Missing {executable}"
        appdata = tmp_path / "data"
        rom = tmp_path / "fixture.gb"
        shutil.copyfile(FIXTURE, rom)
        for name in ("home", "config", "data", "cache", "runtime"):
            (tmp_path / name).mkdir(mode=0o700)
        descriptors = appdata / "mgba-willow/ai/sessions"
        output = tmp_path / "previews"
        env = {
            **os.environ, "HOME": str(tmp_path / "home"), "LOCALAPPDATA": str(appdata),
            "XDG_CONFIG_HOME": str(tmp_path / "config"), "XDG_DATA_HOME": str(appdata),
            "XDG_CACHE_HOME": str(tmp_path / "cache"), "XDG_RUNTIME_DIR": str(tmp_path / "runtime"),
            "QT_QPA_PLATFORM": "offscreen", "SDL_AUDIODRIVER": "dummy",
            "PULSE_SERVER": f"unix:{tmp_path / 'disabled-audio'}",
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={tmp_path / 'disabled-dbus'}",
            "WILLOW_MOBILE_SCRIPT": "",
        }
        env.pop("WILLOW_START_MINIMIZED", None)
        log = tmp_path / "qt.log"
        # QLocalServer has a short Unix socket path limit.
        with tempfile.TemporaryDirectory(prefix="willow-") as socket_dir, log.open("w") as logs:
            env["TMPDIR"] = socket_dir
            common = ["--json", "--session-dir", str(descriptors), "--output-root", str(output)]
            process = subprocess.Popen(
                [str(executable), "-C", "updateAutoCheck=0", "-C", "useDiscordPresence=0",
                 "-C", "videoRenderer=0", str(rom)], env=env, stdout=logs, stderr=logs,
            )
            try:
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline and process.poll() is None:
                    result = self._run(*common, "session", "list", env=env)
                    sessions = json.loads(result.stdout)["sessions"]
                    if sessions and sessions[0]["started"]:
                        break
                    time.sleep(0.1)
                else:
                    raise AssertionError(f"Private Qt session did not start. See {log}")

                assert len(sessions) == 1
                assert sessions[0]["platform"] == "GB/GBC"
                session_id = sessions[0]["session_id"]
                descriptor = json.loads((descriptors / f"{session_id}.json").read_text())
                assert descriptor["pid"] == process.pid
                common += ["--session", session_id]
                repl = self._run(
                    *common,
                    input=("game call observe '{\"screenshot\":false}'\n"
                           "session list\n"
                           "game call observe '{\"screenshot\":false}'\nexit\n"),
                    env={**env, "MGBA_WILLOW_SESSION_ID": str(uuid4())},
                )
                before, discovery, after = map(json.loads, repl.stdout.splitlines())
                assert before["session_id"] == after["session_id"] == session_id
                assert discovery["sessions"][0]["connected_clients"] == 1
                sessions = json.loads(self._run(*common, "session", "list", env=env).stdout)
                assert sessions["sessions"][0]["connected_clients"] == 0

                def run_json(*arguments: str) -> dict:
                    result = self._run(*common, *arguments, env=env)
                    return json.loads(result.stdout)

                observed = run_json("game", "call", "observe", '{"screenshot":false,"full_state":true}')
                assert observed["game_state"]["supported"] is False
                pressed = run_json("game", "call", "press", '{"button":"A","screenshot":false}')
                assert pressed["action_end_frame"] > pressed["action_start_frame"]
                run_json("game", "call", "save_checkpoint", '{"name":"fixture"}')
                state, = appdata.glob("mgba-willow/ai/checkpoints/*/fixture.state")
                assert state.stat().st_size > 1000
                restored = run_json("game", "call", "load_checkpoint", '{"name":"fixture"}')
                assert restored["png"]

                first = run_json("preview", "capture")
                assert first["protocol_version"] == "preview-bundle/v1"
                assert first["source"]["session_id"] == session_id
                bundle = Path(first["_bundle_dir"])
                hero, = first["artifacts"]
                assert (hero["role"], hero["media_type"], hero["width"], hero["height"]) == (
                    "hero", "image/png", 160, 144,
                )
                frame = bundle / hero["path"]
                assert frame.stat().st_size == hero["bytes"]
                with Image.open(frame) as image:
                    image.load()
                    assert image.format == "PNG"
                    assert image.size == (160, 144)
                    assert image.convert("L").getextrema() == (0, 255)
                summary = json.loads((bundle / first["summary_path"]).read_text())
                assert isinstance(summary["atomic"], bool)
                assert json.loads(Path(first["_manifest_path"]).read_text())["bundle_id"] == first["bundle_id"]
                print(f"Native preview: {frame} ({hero['bytes']} bytes)")
                second = run_json("preview", "capture")
                assert second["bundle_id"] != first["bundle_id"]
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=5)

            assert run_json("preview", "latest")["bundle_id"] == second["bundle_id"]
