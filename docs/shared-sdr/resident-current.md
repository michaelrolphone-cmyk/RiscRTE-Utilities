# Current Waterfall resident component

`scripts/build_resident_sdr.py` provides an explicit current-source route for
the existing Waterfall controller to use the shared canvas and resident OS UI.
It produces one native foreground ELF and the `1.0.1` resident manifest from
`Apps/shared_sdr/waterfall.resident.json`. It does not change a product selection,
boot policy, storage route, data namespace or grant list.

## Source and lifecycle ownership

The current `Apps/waterfall.c`, RF model, controller, input, persistence and
receiver implementations remain unchanged. The new route uses the retained
PR #123 canvas transport and checked optional-provider custody with an explicit
resident-only lifecycle. The historical `build_shared_sdr.py`, adapter and
lifecycle recipes, sleep source and `waterfall.json` remain reproducible.

The resident route compiles no Quick Controls renderer, local Quick sheet or
local native-sleep implementation. Read-only Contexts preference serialization
remains a data contract. A clean refusal from an old or legacy Runtime makes
this foreground unavailable; it does not select an application-owned OS UI.
Malformed replies, identity changes and retained capabilities remain terminal.

The selected Runtime supplies callback pointers for both resident roles and
checks the invocation authority inside each callback. The foreground validates
the role, ABI, invocation and checkpoint callback. It does not mistake the
presence of a host callback pointer for host authority or call those methods.

Controls requests wait for pending frame, paper, input and peripheral ownership
to settle before the resident checkpoint. A busy reply preserves the pending
request. Unknown or retained replies fence further provider I/O. The existing
`app_before_launch` guard stops RF capture before Controls: history, selection,
view and model stay owned by the same foreground, and the user explicitly
chooses Start to resume capture after returning. No automatic capture restart
is promised. Continuous capture and retry backoff inhibit resident policy.

Home targets `default.elf` through the resident protocol and resumes the host
without a foreground launch. The existing root Back action still targets
`springboard.elf`; these are separate controller intentions.

## Exact source inputs

| Input | Revision |
| --- | --- |
| Installed System adapter | `96742a20af660808cae6cd3a36eadd12a83a460f` |
| Shared canvas System SDK/provider | `710b200021b983ea55eb86a6fbddbbf5ce10a984` |
| Selected Runtime | `712ecc3f894dba99d9c9638941778a82f5856b97` |
| Frozen Runtime SDK contract | `e5ee871ea647a6718651a983d76985f67d10db75` |
| Watch headers and faces | `6e82fdcaec0b73ed700d2104cfb4d94f011c19d4` |
| Existing resident original-custody gate | `aa9b0db30c4c265e480f62b7b193fb2ffe8f10c4` |

The compiler is the official Xtensa 15.2.0 release `esp-15.2.0_20251204`;
the builder verifies its binary SHA-256. Dependency file hashes, complete
commands, generated adapter, headers, source revision and dirty status are
recorded. Qualification requires a committed clean source tree. `--allow-dirty`
is an explicitly recorded development option, not a clean-source qualification.

The builder retains `waterfall.full.elf` before compaction and independently
repeats both the original and compact outputs. Compaction removes only
`.xt.lit`, `.xt.prop` and local symbols with the existing `objcopy --discard-all`
contract. Global/weak symbols and compiler metadata remain available for the
unchanged System cohort gate. The original supplies local function/object and
source-file custody; a compact file is never relabeled as its own original.

## Qualification boundaries

The `Current resident Waterfall` workflow runs four distinct checks:

1. Two clean native builds must have identical complete originals, compact
   ELFs and manifests, with a literal role-2 descriptor and no embedded Quick.
2. `test_resident_sdr_target.py` calls the unchanged System `quick_ownership`
   gate with that original and uses the selected production Runtime ELF
   validator for both artifacts, normally and under ASan/UBSan. It checks
   rejection of a missing Runtime import, unsafe state and a corrupt header.
3. `test_resident_sdr_canvas.py` runs the current RF controller against the
   actual logical canvas provider and retained geometry/pixel oracle, normally
   and under ASan/UBSan. Resident callbacks and hardware peripherals are host
   doubles. Cases include geometry, rotation, insets, capture, retries, pending
   frames, Controls, Home/Back, malformed roles and retained custody. Leak
   checking is disabled for intentionally retained-custody cases; ordinary
   ownership cleanup is asserted explicitly.
4. The selected Runtime's own shell and policy suites exercise its actual
   Runtime/Graph/host-ELF dispatch, independently of the callback doubles.

These checks establish a component boundary. The pinned canvas provider is
single-session: another `open` returns BUSY while the first session exists,
even when quiesced. The current Home overview and Waterfall both keep a session
across a resident handoff. Therefore the callback-double suite does not prove
an actual Home → Waterfall → Controls cycle sharing one canvas provider.
An independently qualified System/provider handoff correction and exact
product selection are still needed. Receipts keep
`product_selection_qualified=false`; this route claims no installation,
emulator execution, physical-device testing or whole-catalog completion.

## Current controller and historical stages

`test_rf_shared_input_safety.py` keeps its default strict historical verdict.
The opt-in `--current-stage` mode requires both exact source references and
attribution. It still checks all behavior and storage guards, exact
candidate/predecessor equality, and all nine existing profiles against the
unchanged `rf-stages-v1.json` hashes. Historical literal mismatches and their
diffs remain recorded; no region is ignored and no lock is regenerated.
An unrecorded controller, input or storage change still fails.

The token digest includes all `cc -E -P` output, including host libc declarations.
Local replay on Debian 13.7, GCC 14.2.0-19 and glibc 2.41-12+deb13u6 differs from
the recorded Ubuntu 24.04.5 runner image `20261122.23.1`. Local line-marker
inspection confirms 36 system/compiler headers enter the historical stream.
That is evidence of host-header participation, not full attribution of every
locked-hash mismatch: the historical jobs did not retain their complete
preprocessed streams. Local candidate/predecessor equality and passing
behavior therefore remain separate from the frozen-stage gate. A failed
locked-stage replay is retained as a failure until its exact environment or
hosted result verifies the immutable hashes.
