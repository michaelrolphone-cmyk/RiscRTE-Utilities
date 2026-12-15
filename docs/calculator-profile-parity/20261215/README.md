# Calculator regression recovery qualification — December 15, 2026

The Calculator coverage from [Utilities PR #127](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/pull/127)
is recovered in the existing [consolidated PR #126](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/pull/126).
The final local normal and ASan/UBSan runs pass the original **128 parity cases and
1,176 paired refresh checks**, plus the preserved arithmetic oracle.

The tested source is commit
[`7aea093af2c799573ba4561a9d21943929863be3`](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/commit/7aea093af2c799573ba4561a9d21943929863be3),
tree `6a7910769f987d7bbd687e8f79e63535e89f66ae`. Both final parity receipts identify
that commit with a clean worktree. This directory is subsequently retained as
evidence; adding it does not change the tested application or fixture inputs.

The source commit preserves both the consolidated head `8b4693ca14b94dd4b24ebb601585f73fd5b7ea43`
and original PR #127 commit `042be24c273f6c2b085016c6e184d2975f89e34a` as parents.
The active shared Calculator controller, arithmetic core, manifest and builder
remain unchanged. The obsolete geometry harness is replaced; no device-specific
Calculator application is restored.

## Actual local results

Counts below are **per execution mode**, not summed into larger numbers of unique
tests. The existing controller suite also runs the core oracle; repeating it does
not add new arithmetic vectors.

| Check | Normal | ASan/UBSan | Evidence |
| --- | ---: | ---: | --- |
| Recovered exact PR #127 parity cohort | 128 passed | 128 passed | [Normal report](parity-normal/results.json), [sanitized report](parity-sanitized/results.json) |
| Recovered paired geometry refreshes | 1,176 passed | 1,176 passed | Same reports, `cohorts.recovered` |
| Additional existing sign/delete/clear sequences | 104 passed | 104 passed | Same reports, `cohorts.additional_core_sequences` |
| Additional paired refreshes | 880 passed | 880 passed | Same additional cohort |
| Independent arithmetic oracle | 60,000 passed | 60,000 passed | [Normal core log](parity-normal/core.log), [sanitized core log](parity-sanitized/core.log) |
| Random full-width divider oracle | 30,000 passed | 30,000 passed | Same core logs; 121 edge pairs also run |
| Existing semantic Calculator/controller cases | 27 passed | 27 passed | [Normal log](scene-normal.log), [sanitized log](scene-sanitized.log) |
| Actual Runtime/ELF lifecycle cases | 7 passed | 7 passed | [Normal Runtime report](runtime-normal/results.json), [sanitized Runtime report](runtime-sanitized/results.json) |
| Intentional controller mutation controls | 2 rejected | 2 rejected | Both parity reports and their retained assertion logs |

The combined parity suite therefore executes **232 cases and 2,056 paired refresh
checks in each mode**. It also checks 232 cancelled touch gestures and 2,056
held-confirm frames per mode. Those probes do not inflate the recovered cohort.

The [16 shared-builder contract tests](shared-builder.log) pass separately. The
existing scene tests retain error, malformed/stale/replayed event, missing
capability, retained operation, close/release, context-loss and resident-handoff
coverage.

The seven actual Runtime cases cover paper 800×480, Watch 240×240 and AMOLED
410×502 with demand and retained providers, plus a Watch run without UI.
Production Runtime, provider graph, ELF loading/unloading, scene provider and
Calculator execute with deterministic physical-device doubles. Every case
verifies two actual application unloads. These Runtime cases are separate from
the parity fixture, whose Runtime/resident boundary is a double.

## What the port tests

The exact 16 original sequences contain 147 calculation keys. They run across
four geometries and two input paths, preserving `16 × 4 × 2 = 128` cases and
`147 × 4 × 2 = 1,176` refresh checks. Thirteen further sequences already present
in the unchanged core suite contain 110 keys and are reported separately.

| Capability fixture | Geometry | Production presentation profile | Input paths |
| --- | --- | --- | --- |
| Watch S3 | 240×240 | Compact RGB565 color | Touch and buttons |
| Waveshare portrait | 410×502 | Compact RGB565 color | Touch and buttons |
| Waveshare landscape | 502×410 | Compact RGB565 color | Touch and buttons |
| X4 portrait | 480×800 | MONO1 paper | Touch and buttons |

The unmodified shared application uses the production scene host, keypad layout,
hit testing, navigation and rasterizer. Only the physical devices and
Runtime/resident API boundary are doubled. Key selection follows independently
mapped displayed labels; it does not search the application's dispatch array and
silently compensate for a wrong mapping. Raw touch and button frames produce the
scene events through production code.

Each calculation key compares display text, value, accumulator, repeat operand,
pending/repeat operators, editing, waiting and error state. It also checks the
semantic display, including intermediate errors. A separate run of the original
`tests/calculator_core_failures.c` supplies the independent arithmetic oracle;
the per-key reference to the shared core does not replace it.

A refresh check is a complete **change/restore pair**. The actual Calculator
resident policy handoff snapshots navigation and closes the scene. The physical
display boundary changes dimensions, and the application reopens the same
document/navigation. A second handoff restores the original geometry. Both
phases must rebuild the hit map, finish guarded production raster output, preserve
all Calculator state and the document revision, and render the preserved focus.
The test never calls removed native geometry or writes provider layout internals.

The two temporary source mutations replace key dispatch or reset state during a
resident handoff. Each mutant compiles successfully and then fails an assertion.
Compilation failures, timeouts, loader errors and sanitizer crashes are not
accepted as successful detection. The mutated inputs never change the repository
or shipped application.

## Native target and input identity

The existing builder produced and repeated one canonical Xtensa ESP32-S3 ELF:

| Property | Observed value |
| --- | --- |
| Size | 14,000 bytes |
| SHA-256 | `6d45421d2a93312e1a4c1b1eb6e2922df2ba4b01f061d34571747e7be790f4a5` |
| Compiler | Espressif `esp-15.2.0_20251204`, GCC 15.2.0 |
| Repeated build | Same size and SHA-256 |
| X4, T-Watch and Waveshare selections | Exact copies of the same canonical bytes |
| Device-specific application defines | None |

The [canonical ELF](target/calculator.elf), [manifest](target/calculator.json),
[package/reproducibility receipt](target/packages.json),
[compiler dependency receipt](target/dependencies.json) and
[structural-validation output](target/build.log) are retained. This is native
build and selection evidence, not device installation or execution.

The dependency cohort is the owning workflow's existing selection:

| Repository | Exact revision |
| --- | --- |
| Utilities | `7aea093af2c799573ba4561a9d21943929863be3` |
| Runtime | `13eca114cb58469cf6004fafc3da84fbd9d29beb` |
| System scene provider and SDK | `734f3171a743bbcefc90fb8d843981b77965bc12` |

[Source-input verification](source-input-verification.json) checks every retained
compiler-closure repository input, staged SDK input or exact recorded origin,
standard header, and compiler binary against its hash. Utilities inputs are also
checked against the frozen source commit. There are **zero mismatches**. The
earlier normal Runtime/native executions use the same unchanged production
inputs; their original receipts are retained without rewriting their provenance.

The arithmetic oracle is byte-identical to PR #127, SHA-256
`147a81e3428071027a8f88e7e7b7a2a4a646f2b443f5d9ef4f6c6b0024f45211`.

## Separate observed software issue

The selected historical System provider defers focus repaint for some touch
actions that leave Calculator's visible document unchanged. For example, touching
the initial `0` changes logical focus while the displayed value stays `0`.
`activate()` changes the focus but does not invalidate the view, and Calculator
correctly avoids submitting an identical document.

The final suite records **44 such pre-refresh observations in each mode**. It
strictly verifies correct rendered focus after **both** required refresh phases.
This behavior is a separate observed software issue, not a hardware-only
qualification gap and not something this coverage recovery claims to repair.

The [minimal reproduction](observations/noop-focus-repro.json) retains a one-key
Watch touch run. The [earlier failed assertion](observations/earlier-stronger-focus-assertion.log)
and its [compiler closure](observations/earlier-stronger-assertion-dependencies.json)
are retained as scope-review evidence. That exploratory assertion demanded
immediate rendered/logical focus equality after every action, beyond the original
per-refresh preservation contract. It is not a failure of the final suite and is
not one of its intentional mutation controls. A provider that repaints immediately
can pass the final suite with zero deferred-focus observations.

## Provenance correction caught during evidence review

An earlier output directory was named `runtime-sanitized`, but its command omitted
`--sanitize`. Its own report says `sanitize: false`, and its compiler closure has
no sanitizer flags. The [original receipts](observations/excluded-runtime-repeat-normal/)
remain explicitly excluded from sanitizer counts; they are a redundant normal
execution.

The command was corrected and run in a new `runtime-asan-ubsan` directory. The
retained [sanitized Runtime report](runtime-sanitized/results.json) says
`sanitize: true`, all seven cases passed, and all 19 translation units in its
[closure](runtime-sanitized/dependencies.json) include
`-fsanitize=address,undefined` and `-fno-sanitize-recover=all`. The existing scene
sanitizer binaries were also independently checked for
[ASan and UBSan imports](scene-sanitized-instrumentation.json).

## Remaining device qualification

No physical device was used by these runs. Installed-product and provider
admission, physical display timing/ghosting, physical input timing, orientation,
and on-device resident-control behavior remain unqualified. Both input paths at
a geometry are host capability fixtures; they do not establish that each board
exposes both physical input devices.

Badge ABI/provider admission remains unknown without an admission or installed
provider receipt. The current Calculator manifest requests optional `ui.scene`;
the obsolete portable display/touch ABI is not used to declare Badge supported or
unsupported.

The existing shared-scene workflow now includes the recovered suite in both
modes. This local packet does not claim a hosted CI result, merge to main,
deployment or physical-device acceptance.

## Reproduce and inspect

From the Utilities checkout, with the pinned Runtime and System checkouts beside
it and fresh output directories:

```sh
python3 tests/test_calculator_profile_parity.py \
  --runtime ../Runtime --system-apps ../System --output ../parity-normal
python3 tests/test_calculator_profile_parity.py \
  --runtime ../Runtime --system-apps ../System --output ../parity-sanitized --sanitize
python3 scripts/test_calculator_runtime.py \
  --runtime ../Runtime --system-apps ../System --output ../runtime-normal
python3 scripts/test_calculator_runtime.py \
  --runtime ../Runtime --system-apps ../System --output ../runtime-sanitized --sanitize
```

The [qualification summary](qualification.json) maps each claim to its receipt.
[The retention index](retention-index.json) records the original path, exact byte
count and SHA-256 of every copied evidence file. No copied report or dependency
receipt is normalized or edited. The full per-case results remain in the two
parity reports; successful repetitive stdout logs are represented there, while
the core, failure-control, scope-review and Runtime logs are retained separately.

Run `sha256sum -c SHA256SUMS` inside this directory to verify the retained files.
