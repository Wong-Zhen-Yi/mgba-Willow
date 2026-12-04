# Test plan

- `test_core.py` covers argument parsing, explicit session selection, local
  tool discovery, connection cleanup, and rejection of absent or malformed
  preview PNG data using synthetic inputs. It checks event delivery across
  repeated REPL commands and continued dispatch after a command interrupt.
- `test_full_e2e.py` exercises the installed entry point and the real Qt
  bridge. Start a private Qt process with a copied repository Game Boy test
  ROM and isolated profile. Discover its ID, observe its game state, send one
  button press, write and restore a named checkpoint, and capture a native
  preview. Validate PNG decoding, pixel dimensions, manifest metadata and
  cached lookup after the emulator exits. Exercise default REPL with piped input.

## Test results

Linux, Python 3.14.4. Ran pytest from outside the checkout with the installed wheel, `CLI_ANYTHING_FORCE_INSTALLED=1`, and a private network namespace.

```text
============================= test session starts ==============================
platform linux -- Python 3.14.4, pytest-9.2.0, pluggy-1.7.0 -- /tmp/mgba-willow-cli-venv/bin/python
cachedir: .pytest_cache
rootdir: /home/wong2014/Documents/GitHub/mgba-Willow/agent-harness
plugins: anyio-4.16.0
collecting ... [_resolve_cli] Using installed command: /tmp/mgba-willow-cli-venv/bin/cli-anything-mgba-willow
collected 12 items

../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_invalid_invocation[arguments0-Specify --session ID] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_invalid_invocation[arguments1-must be a JSON object] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_invalid_invocation[arguments2-Expecting property name] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_invalid_invocation[arguments3-Invalid value] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_invalid_invocation[arguments4-valid UUID] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_missing_or_invalid_png[None-WillowError] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_missing_or_invalid_png[AAAA-WillowError] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_rejects_missing_or_invalid_png[broken?-ValueError] PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_latest_without_a_bundle PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_core.py::test_press_primes_policy_and_releases_connection PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_full_e2e.py::TestCLISubprocess::test_help_and_default_repl PASSED
../home/wong2014/Documents/GitHub/mgba-Willow/agent-harness/cli_anything/mgba_willow/tests/test_full_e2e.py::TestCLISubprocess::test_native_checkpoint_and_preview Native preview: /tmp/pytest-of-wong2014/pytest-26/test_native_checkpoint_and_pre0/previews/241c29f7-7cf3-42ec-950e-2fbb72e33ab0/mgba-willow/frame/20261204T011312472246Z_e6ef3a16_frame/artifacts/frame.png (1238 bytes)
PASSED

============================== 12 passed in 2.91s ==============================
```

All 12 harness tests passed in 2.91 seconds. The existing Python controller
suite also passed all 22 tests. `pip check` found no broken requirements.

The Qt workflow used a copied GB test ROM. The preview image decoded as
160 × 144 PNG with black and white pixels. Windows named-pipe execution,
macOS, and live Emerald gameplay were outside this run.

## REPL follow-up verification

The Linux run against the rebuilt Qt app and separately installed harness
passed 38 tests and 122 subtests across the harness and Python controller.
The offscreen GB workflow confirmed that Qt kept one client attached between
REPL calls and released it on exit. Synthetic responses exercised Emerald
event delivery, EOF recovery, and continuing after an interrupted command.
