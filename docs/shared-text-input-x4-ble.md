# BLE shared text-input: X4 paper and Watch source checkpoint

The original source-and-host-test checkpoint is preserved below. The locally reserved X4 0.2.19 successor profile and target qualification are documented in [x4-ble-shared-text-target.md](x4-ble-shared-text-target.md). Neither is a published or hardware-qualified release.

## Source custody

- Shared BLE client base: `e962715ac0f900d1d380dc29333ecf2e259465f3`.
- Installed X4 paper frontend: Utilities `bda1c2ec01d2c18e39f822fbcf6cc8ac3b12aa9e`, `Apps/ble_scanner.c` and `Apps/ble_scanner_paper.inc`.
- Final shared host/profile: System `52cac98887d5823302abb997c0fcb2e70f8c25f0`, following `6bc3692f5569e81ef9f8b519f7254f4f77056097`.
- Native-custody host fixture uses Runtime SDK from `5a5c14de2dbcf189d1ca4912dfde1773a4d9813d` or an identical later SDK snapshot. The generated test receipt records the actual revision.
- Scanner provider fixture: Drivers `aa5ce0140102bf4d1039e5f208588a6793d06b28`.

At the original checkpoint, the source manifest said BLE `0.2.16`. Installed X4 used a separate `0.2.18` build override. That checkpoint assigned no successor. The current isolated integration reserves `0.2.19` after checking live refs and all-state pull requests; it updates source, native profile, catalog identity and receipts coherently. Do not deploy under either historical version.

## Preserved behavior

The entrypoint selects paper presentation when the adapter offers it, including the X4 logical 480×800 viewport over its physical 800×480 MONO1 panel. It retains the Watch 240×240 frontend. Paper list selection, six visible rows, detail pagination, native-toolbar release replay, Bluetooth enable, Back/navigation, and three-second scan repaint cadence come from the installed frontend. The scanner provider and display driver are unchanged.

Both frontends now use only `PortableTextInputClient` and the one `ui.text-input` provider. The local Watch/paper keyboard key tables, hit-testing, and keyboard rendering are absent from BLE. Naming still closes scanner custody first, suspends the app presenter, exchanges copied text, closes the shared session and grant, resumes the presenter, then verifies alias persistence. Failed saves preserve the draft for retry. Uncertain modal cleanup fences launch and retains the invocation.

The generic BLE build script also preserves the installed paper/rotation/navigation/partial-damage/Home/Quick Actions options while requiring exactly one `ui.text-input@1` native manifest entry. It does not replace the full X4 resident product recipe or reproduce its complete installed flags/catalog.

## Physical orientation correction

The installed app's `PORTABLE_DISPLAY_ROTATION=90` maps `(x,y)` to `(y,479−x)` on the native panel. The shared scene profile previously selected scene rotation 90, mapping `(x,y)` to `(799−y,x)`: the editor was upside-down and visible keys disagreed with touch coordinates.

System `52cac988` selects scene rotation 270 and touch rotation 0 in the centralized production `PROFILE_FLAGS`. This matches the installed app's physical mapping and the GT911's already-portrait coordinates. The portrait profile version is `0.1.1`; its old `0.1.0` policy is superseded for X4. The BLE fixture compiles the actual profile source using those production flags and checks physical keyboard pixels independently of the shared transform. It also asserts low-latency intent for every paper app/editor presentation.

## Host qualification available from this checkout

The current cleanup entry point is tracked at
`scripts/test_ble_cleanup_retry.py`. Run from the repository root:

<!-- cleanup-command -->
```sh
python3 scripts/test_ble_cleanup_retry.py --output build/ble-cleanup-function
```

Prerequisites: Python 3.9 or newer (standard library only) and a C11 compiler
named `cc` on PATH, such as Clang or GCC. Use `--cc /path/to/compiler` to
select another executable. No System, Drivers, Runtime or presentation SDK
checkout is needed for this bounded test. All inputs are checkout-local:
`Apps/ble_scanner.c`, `test/native_apps/ble_cleanup_function_test.c`, and
the runner above. The runner extracts the current production `active()`
and `portable_radio_suspend()` definitions verbatim and compiles them with
minimal host API doubles. It fails if either definition cannot be found;
it does not substitute a copy of the cleanup algorithm.

This runs **11 function-level cases**: close and grant-release refusal counts
0, 1, 3 and permanent (8 cases), uncertain entry, retained naming entry, and
restore failure. Assertions check ownership/token retention, 50 ms waits,
callback ordering, retry counts and successful cleanup. Permanent refusal
escapes after twelve waits in the test only. Outputs are the generated C,
executable, `run.log` and `results.json` with source hashes beneath the
selected output directory. `--check-only` checks arguments and source
availability without compiling or claiming any cases passed.

This test **does not reproduce the historical 112** app/adapter/provider
cases. It does not test ABI compatibility, full-app UI paths, sanitizers,
Runtime dispatch, physical radio timing, panel/touch or hardware sleep.
Those require separate integration and hardware qualification.

Check the documented path/arguments and run the bounded regression with:

```sh
python3 tests/test_ble_qualification_docs.py
```

The test resolves paths relative to the repository, rejects missing scripts,
unsupported or missing arguments and nonzero CLI exits, and includes a
negative control that removes the production close-retry loop.

The existing inventory, scanner and renderer tests are unchanged. Their
external dependency requirements remain separate from this cleanup command.

## Current paper rendering qualification

```sh
python scripts/test_ble_paper_renderer.py --system-apps "$SYSTEM" --drivers "$DRIVERS"
```

The restored paper command runs the existing shared-provider renderer with the
production BLE app, adapter, BLE sensor driver, scene host, text host and paper
profile. It executes 11 scenarios in ordinary and sanitized builds (22 replays),
checks 480×800 PPM frames and the fixture assertions, and fails on build, replay
or frame-validation errors. It does not run the historical Watch or native-custody
variants. Runtime is not an input to this path; the old `--runtime` argument is
therefore removed from the current command.

Use compatible source checkouts of `RiscRTE-System-Apps` and `RiscRTE-Drivers`,
plus a host C compiler supporting ASan/UBSan. The paper path was verified with
System-Apps `a7ce86dcd1da6710b516abd00223bbc65dd187a8` and
Drivers `a7ae39994603c4545a3c014f09051ecfc12084d2`.
An explicit `--drivers` takes precedence; otherwise the command uses the
`DRIVERS` environment variable or `RiscRTE-Drivers` beside the System checkout.
Thus the shorter `--system-apps "$SYSTEM"` invocation works with either of
those Drivers configurations. Dependencies are not downloaded by the runner.

Frames and logs are under `build/ble-paper/shared/{0,1}/<scenario>/`.
A successful run writes `build/ble-paper-renderer/summary.json` with dependency
revisions, completed cases and frame hashes. Failed reruns remove the old receipt.
Run `python3 tests/test_documented_commands.py` for the CLI/composition regression
tests; those use validation stubs and mocks and do not constitute host rendering
qualification. The paper command above performs the actual C builds and replays.

## Recorded historical qualification

The following results describe the original host checkpoint, not a fresh run
from this checkout. The previous instructions incorrectly invoked absent
`scripts/test_ble_cleanup_retry.py` and `scripts/test_ble_paper_renderer.py`
as checkout-local files. The current cleanup and paper runners are documented above.
The cleanup runner is a smaller, explicitly scoped replacement.

The original cleanup runner and fixtures can be inspected at Utilities commit
[`7d65d297f7243440da21e98c8685dc391555a72e`](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/tree/7d65d297f7243440da21e98c8685dc391555a72e).
Its `docs/evidence/ble-cleanup-retry/results.json` records 112 executions.
That runner additionally required `--presentation-sdk`, omitted by the old
command. Its System/Drivers revisions and presentation-header hashes are
historical evidence, not a verified retrieval procedure for today's checkout.
Do not mix that runner with current sources or treat its stored results as
current qualification.

Qualification recorded as completed at that checkpoint:

- Six inventory/build-contract tests.
- Existing alias/model/app lifecycle and nine Runtime-loss-boundary tests, ordinary and ASan/UBSan, plus Nova pixel snapshots.
- Existing actual Watch app/adapter/shared-host rendering flows, ordinary and ASan/UBSan.
- 112 scanner cleanup/retry/fault regressions.
- 64 actual `app_main` replays: Watch, X4 paper, and X4 with the production native custody fence, each ordinary and ASan/UBSan. Coverage includes idle, scan/stop, nested Back, accepted naming, touch cancellation, navigation cancellation, missing provider, repeated editing, cancellation followed by two Back steps, and X4 explicit Bluetooth enable/scan.
- Real shared-host unsubscribe failure: native retention is invoked; app finalization preserves live grants/subscriptions, no alias write or launch occurs, and re-entry is rejected.
- Physical 800×480 output with independent upright 480×800 pixel checks and stride guards; real logical touch drives the shared editor.
- Negative control: the unmodified shared BLE `e962715` entrypoint fails the X4 `app_frames > 0` assertion.
- Negative control: the prior portrait scene rotation 90 fails the physical Q-key border assertion.

The dual-profile fixture links the production BLE app, adapter, scanner provider, scene provider, text provider and compiled profile. Display, touch, radio transport, key-value storage and the Runtime function table are host fakes. Its native test exercises the real adapter invocation fence through a fake retention callback; it is not a full product Runtime boot or a radio/panel hardware test. Separate capacity qualification replays the actual BLE naming controller through production Runtime and resident Home, with 26 pinned providers and peak BLE grant use 36/42.

The historical receipt recorded exact revisions, source hashes and all completed cases. The current paper receipt and output paths are listed above.

No target compiler, PlatformIO build, publication, installation, hardware operation, or X4 `.50` product modification was performed for this checkpoint.
