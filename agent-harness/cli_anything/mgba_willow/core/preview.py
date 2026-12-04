"""Publish static preview bundles containing native emulator pixels."""

import base64
import hashlib
from pathlib import Path
import struct
from typing import Any
from uuid import uuid4

from mgba_willow.bridge import WillowError

from cli_anything.mgba_willow import __version__
from cli_anything.mgba_willow.utils.preview_bundle import (
    artifact_record, finalize_bundle, find_latest_manifest, prepare_bundle,
)

SOFTWARE = "mgba-willow"
RECIPE = "frame"
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def capture(observation: dict[str, Any], session: str, root: Path) -> dict[str, Any]:
    """Store a fresh observation under the selected session's preview root."""
    encoded = observation.get("png")
    if not isinstance(encoded, str):
        raise WillowError("The Qt bridge did not return a screenshot. Open a ROM first.")
    png = base64.b64decode(encoded, validate=True)
    if len(png) < 33 or not png.startswith(PNG_SIGNATURE) or png[12:16] != b"IHDR":
        raise WillowError("The Qt bridge returned an invalid PNG header.")
    width, height = struct.unpack_from(">II", png, 16)
    fingerprint = "sha256:" + hashlib.sha256(png).hexdigest()
    root.mkdir(parents=True, exist_ok=True, mode=0o700)
    bundle = prepare_bundle(
        SOFTWARE, RECIPE, "capture", fingerprint,
        options={"capture": uuid4().hex}, harness_version=__version__,
        root_dir=str(root), force=True,
    )
    artifact = Path(bundle["artifacts_dir"]) / "frame.png"
    artifact.write_bytes(png)
    summary = {
        "headline": "Native mGBA framebuffer",
        "game_state": observation.get("game_state"),
        "frame": observation.get("frame"),
        "atomic": observation.get("atomic", False),
    }
    return finalize_bundle(
        bundle["bundle_dir"], bundle["bundle_id"], "capture", SOFTWARE, RECIPE,
        {"session_id": session, "capture_fingerprint": fingerprint},
        [artifact_record(
            bundle["bundle_dir"], str(artifact), artifact_id="hero", role="hero",
            kind="image", label="Native frame", media_type="image/png", width=width, height=height,
        )],
        summary, bundle["cache_key"],
        {"entry_point": "cli-anything-mgba-willow", "harness_version": __version__,
         "backend": "mGBA-Willow Qt bridge"},
    )


def latest(root: Path) -> dict[str, Any]:
    """Read the latest published frame manifest without contacting the emulator."""
    result = find_latest_manifest(SOFTWARE, RECIPE, "capture", root_dir=str(root))
    if result is None:
        raise WillowError("No frame preview exists for this session and output root.")
    return result
