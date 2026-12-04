"""Use Willow's local controller and its shared gameplay policy."""

import asyncio
from pathlib import Path
from typing import Any

from mgba_willow.bridge import WillowError
from mgba_willow.controller import TOOLS, WillowController


GAME_TOOLS = {
    name: tool for name, tool in TOOLS.items()
    if name not in {"list_sessions", "connect", "disconnect", "set_speed"}
}


class Connection:
    """Own the event loop and controller for one CLI invocation."""

    def __init__(self) -> None:
        self.runner = asyncio.Runner()
        self.controller: WillowController | None = None
        self.target: tuple[str, Path | None] | None = None

    def __enter__(self) -> "Connection":
        return self

    def __exit__(self, *_: object) -> None:
        try:
            if self.controller is not None:
                self.runner.run(self.controller.aclose())
        finally:
            self.runner.close()

    async def _call(
        self, name: str, arguments: dict[str, Any], session: str | None, session_dir: Path | None
    ) -> dict[str, Any]:
        if name == "list_sessions":
            return await WillowController(session_dir=session_dir).list_sessions()
        if not session:
            raise WillowError("Specify --session ID. Use 'session list' to find a Qt window.")

        target = (session, session_dir)
        controller = self.controller
        bridge = controller.bridge if controller is not None else None
        if bridge is not None and (bridge.writer.is_closing() or bridge.reader.at_eof()):
            self.target = None
        if controller is None or self.target != target:
            if controller is not None:
                await controller.aclose()
            self.target = None
            self.controller = controller = WillowController(session_dir=session_dir)
            await controller.connect(session)
            if name in {"press", "act", "act_sequence"}:
                await controller.get_game_state(screenshot=False)
            # Keep the support check, while allowing the first visible result
            # to report events from the implicit connection and priming call.
            if controller.state.previous is not None:
                controller.state.previous.pop("recent_events", None)
            self.target = target

        try:
            return await controller.call_tool(name, arguments)
        except (asyncio.CancelledError, KeyboardInterrupt):
            self.target = None
            await controller.aclose()
            raise

    def call(
        self, name: str, arguments: dict[str, Any], session: str | None, session_dir: Path | None
    ) -> dict[str, Any]:
        return self.runner.run(self._call(name, arguments, session, session_dir))


def call(
    name: str, arguments: dict[str, Any], session: str | None, session_dir: Path | None
) -> dict[str, Any]:
    """Run a single tool and close the connection when it returns."""
    with Connection() as connection:
        return connection.call(name, arguments, session, session_dir)
