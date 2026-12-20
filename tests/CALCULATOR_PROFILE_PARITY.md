# Shared Calculator profile parity

This recovers PR [#127](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/pull/127)
(`042be24c273f6c2b085016c6e184d2975f89e34a`) in consolidated PR
[#126](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/pull/126).
The integration preserves the original commit as a merge parent. Its obsolete
native geometry harness is replaced by tests of the active shared Calculator and
the actual modality providers. No device-specific Calculator source is restored.

## Run

Use a C11 compiler with `__int128` support, Python 3, and explicit Runtime/System
checkouts. `CC` can select a compiler. Each output directory must be new.

```sh
python3 tests/test_calculator_profile_parity.py \
  --runtime ../Runtime --system-apps ../System --output ../parity-normal
python3 tests/test_calculator_profile_parity.py \
  --runtime ../Runtime --system-apps ../System --output ../parity-sanitized --sanitize
```

The owning `.github/workflows/shared-scene-apps.yml` runs both modes, preserves
the results, dependency hashes and logs, and also runs the existing scene and
actual Runtime suites. Changes to the Calculator core and recovered tests trigger
that workflow. Its selected default inputs are:

| Dependency | Exact revision |
| --- | --- |
| Runtime | `13eca114cb58469cf6004fafc3da84fbd9d29beb` |
| System scene provider and SDK | `734f3171a743bbcefc90fb8d843981b77965bc12` |

Those are the owning workflow's existing pins. The test runner also accepts other
explicit checkouts and records their identity and complete compiled dependencies.
Success with one cohort is not qualification of a different installed provider.

## What is production code

The test compiles unmodified `Apps/calculator_scene.c` and `calculator_core.h`,
System's `Services/scene_host/host.c` (including its component layout/raster/input
implementation), and two instances of System's `Services/scene_profile/profile.c`.
One profile selects compact RGB565 color, the other MONO1 paper. Only those
provider objects have modality selection flags; the Calculator has none.

The fixture supplies physical display buffers and display-completion receipts,
raw touch events/snapshots, navigation frames, a deterministic clock, and the
Runtime capability/resident-shell API boundary. Rasterization, keypad layout,
hit testing, touch cancellation, navigation selection, semantic event generation,
controller event validation, arithmetic and resident handoff run production code.
The small `scene_host.c` wrapper exposes observations of the provider's computed
hit map and document. It does not invent key coordinates, change the provider's
state or fabricate semantic action events.

The requested key is identified by its displayed label, independently of the
application's dispatch array (`*` uses `x`, `S` uses `+/-`, `B` uses `DEL`). This
prevents the test from hiding an incorrect label/action mapping by pressing a
different visual key. Touch enters through raw down/release events at the real
provider's hit center. Buttons traverse the real provider's focus order and send
confirm/neutral frames. The resulting state and displayed document are checked
after every calculation key, including intermediate errors.

The full Runtime/ELF loader is exercised separately by
`scripts/test_calculator_runtime.py`; this parity fixture's Runtime boundary is a
double. It must not be described as the full Runtime test.

## Recovered and additional coverage

The exact 16 sequences and expected results used by PR #127 are frozen in the
runner. Each must still exist in the unchanged core oracle suite. The runner
fails if a recovered sequence disappears or its expected result changes.

| Profile fixture | Dimensions | Presentation | Input paths |
| --- | --- | --- | --- |
| Watch S3 | 240 × 240 | Compact color | Touch and buttons |
| Waveshare portrait | 410 × 502 | Compact color | Touch and buttons |
| Waveshare landscape | 502 × 410 | Compact color | Touch and buttons |
| X4 portrait | 480 × 800 | Paper | Touch and buttons |

These are capability fixtures. Running both input paths at a geometry does not
assert that its physical board exposes both input devices.

| Cohort | Sequences | Profile/input combinations | Parity cases | Paired refresh cycles |
| --- | ---: | ---: | ---: | ---: |
| Recovered exact #127 cohort | 16 | 8 | 128 | 1,176 |
| Additional existing core sequences containing sign, delete or clear | 13 | 8 | 104 | 880 |
| Combined | 29 | 8 | 232 | 2,056 |

The recovered 16 sequences contain 147 key presses, so 147 × 8 = 1,176.
The other 13 contain 110 key presses. Additional coverage is reported separately
and never counted toward the recovered requirement.

Each parity comparison includes display text, value, accumulator, repeated
operand, pending and repeat operators, editing, waiting, and error state. Every
key is checked against a separate instance of the shared core. Final state is
also compared across all eight profile/input combinations, and every sequence
must match its fixed expected decimal result.

The independent arithmetic oracle remains `tests/calculator_core_failures.c`:
60,000 `__int128` arithmetic comparisons, 30,000 random divider comparisons,
121 full-width divider edge pairs, all 29 decimal/tool/recovery examples, and its
error/overflow/invalid-argument assertions. Its Git blob is unchanged from #127.
Calling the shared core as the per-key state reference does not replace that
independent oracle.

## What a refresh check means now

The production scene provider obtains physical geometry when a scene opens.
After each settled calculation key, the resident-shell boundary requests the
existing policy handoff. The application snapshots navigation, closes its scene,
and dispatches the checkpoint. The boundary changes the display dimensions; the
application then reopens the same semantic document with the saved navigation.
A second policy handoff restores the original geometry.

Both legs must read the physical display information, finish an actual
production raster/presentation, rebuild the provider hit map, and preserve all
Calculator state, the document revision and navigation focus. A refresh cycle is
this entire change/restore pair, counted once. The provider session identifier
can change because these are real close/open operations. The test does not call
removed `calculator_native_open` geometry or directly resize provider internals.

This is a deterministic presentation-refresh qualification of the current
resident lifecycle. It is not a claim that a physical device automatically
changes orientation through that policy request.

## Rejection controls and evidence

The input fixture checks a cancelled off-key touch gesture and held confirm
frames without inflating the 128-case baseline. The original scene suite remains
responsible for malformed/stale/replayed scene events, missing capabilities,
retained operations, failed close/release, context loss, and resident controls.

Two temporary source mutations must fail an assertion: wrong key dispatch and
resetting Calculator state during a resident handoff. The runner verifies that
each mutated build succeeds, then requires an assertion abort from execution.
A compiler failure, timeout, loader error or sanitizer crash does not count as a
detected regression. These temporary inputs never modify the repository or the
target app.

The selected historical System provider has a separate immediate-focus redraw
gap: `activate()` changes logical focus but does not mark the view dirty. If the
Calculator action leaves its visible document unchanged (for example the initial
touch on `0`), the controller correctly avoids a redundant document update, and
the old highlight can remain until the next render. The fixture reports every
such pre-refresh observation as `deferred_focus_renders`. It requires equality
between rendered and logical navigation at **both completed refresh phases**.
This observation is not hidden as a hardware-only limitation or represented as
fixed by the recovery. A later provider that repaints immediately can pass with
zero observations. The original suite checked selection preservation across
refresh, not immediate focus repaint after a numeric no-op.

`results.json` records each input sequence/result, the separate cohort counts,
source revisions, worktree state, source and binary hashes, compiler commands,
and rejection-control outcomes. `dependencies.json` records the complete
translation-unit closure and exact origins of staged SDK headers. The logs keep
failed assertion evidence for the intentional mutations.

## Qualification limits

Host parity, actual Runtime loading, and target ELF/selection checks are separate
evidence. None establishes installed-product admission, physical display refresh
timing/ghosting, physical touch/button behavior, or hardware orientation and
resident-control acceptance. Those checks remain for the actual selected device
and provider cohort.

Badge support remains unknown without a product admission and installed-provider
receipt. The current shared manifest is `Apps/calculator_scene.json` and requests
optional `ui.scene`; the obsolete legacy display/touch ABI wording is not used to
declare Badge supported or unsupported.
