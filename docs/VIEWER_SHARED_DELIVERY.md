# Shared Viewer delivery

## Scope and preservation

Task `1dbd802d-3e68-4e90-985c-05c739d29c34`, original eight-point estimate. The custom renderer, OBJ/STL parsers, shading, preview atlas, touch transforms and controller implementation remain the existing `Apps/model_viewer.c` and `model_viewer_*.h`; native layout fixes from merged PR84 are reused, not rewritten as a scene UI. Hollow Trail retains its original adapter.

`lib/ViewerCanvas/client.c` adapts the existing engine to `ui.canvas@1`. It requests responsive logical dimensions, uses the existing extent limits, preserves queued-frame ownership, and converts the engine's one-is-black bitmap to the public one-is-white logical MONO1 encoding. Physical format, rotation, insets and touch mapping live in the System canvas provider and existing presentation profile. There are no device-class selections in the application.

## Capability and data behavior

The shared manifest requires canvas; missing/invalid presentation refuses startup with a Runtime diagnostic. Storage, selected-file sources and controllers are optional. Built-in cube remains available without storage. Saved OBJ/STL use the original private app-data names and namespace. Legacy X4 selected SD paths and Watch/Waveshare immutable file.open.source handoff both remain supported; short reads and BUSY are handled without manufacturing storage authority. Existing saved-file unavailable messaging remains in the renderer. Input gaps cancel gestures rather than create taps. Retained or uncertain provider custody retains the invocation and its allocations.

Product packaging transfers only the original Viewer display/touch/navigation grants behind its canvas provider, adds its canvas grant, and reuses each product's existing presentation profile. It preserves all other app policies, private namespaces, files, grants and image-source routes. No controller permission or external-volume authority is invented.

## Qualification and artifact boundaries

The owning workflow `.github/workflows/shared-viewer.yml` pins original product inputs, source repositories, boot-store readers and compiler. It exercises the actual renderer/client with the actual canvas provider, builds the complete Viewer twice, compares every ELF byte, validates the target structure, reconstructs original Watch/Waveshare/X4 stores and external SD packages, and runs the existing native Runtime graph/admission fixtures in normal and sanitized modes.

Provider metadata alone is compacted using System's proven loader-metadata-v3 method. Full provider sidecars and linker originals are retained; allocated bytes, loader sections, symbols, relocation targets and entrypoint are checked, alongside corruption rejection and deterministic compaction. The canonical Viewer ELF itself is complete, not reduced to an allocated-section hash.

Internal before/after inventory roots are separate from external SD before/after roots. SD byte identity and readback are packaging evidence, not claims that external target instructions executed. Native Runtime admission uses actual manifest/store authority and loader graph fixtures; no physical hardware execution is claimed.

A provider defect discovered by the optimized integration suite is corrected in System PR184: geometry equality compares values, not indeterminate C struct padding. The source includes poisoned-padding and every-field-change regression checks at O2.

## Resident system controls, version 1.5.0

The existing Utilities consolidation PR126 (`collapse/utilities-recent-20261115`)
contains all ten PR118 delivery files unchanged at its starting revision
`e7dd9dd96f51ebb769e68242368a18548dced736`. This increment belongs to universal
default-owned Quick Actions task `0f11708f-5e6c-4020-8bd9-af18042d7ce3`; the completed
Viewer source-unification task remains completed. PR126 is the delivery owner.

The shared ELF exports the Runtime's literal foreground resident descriptor.
System controls run through the admitted resident host. No Quick Actions view,
controller, renderer, physical display selection, or new host is compiled into
Viewer. The existing Runtime `0052d1fc42e9cfc82d626c5a247d460919c87935` and System
canvas `fa08d9716843ce629b2f8c94c7a0fc3d26dd9998` contracts suffice.

The shared build enables an explicit safe boundary in the existing Viewer main
and error loops. Ordinary `poll()` only latches the controls request: polling
inside an OBJ/STL read or a raster pass cannot transfer focus. At a requested
boundary, Viewer freezes the frame producer, drains the latest coalesced image,
and closes the canvas before calling the host. This prevents held camera motion
from indefinitely starving the request. Clean BUSY replies retain the request
for another boundary; uncertain ownership retains the invocation and permits no
further provider work.

Model triangles, selected source, camera transform, touch mode, shading, preview
state, and private raster buffers stay with the live application. Return reopens
the canvas and cancels input gestures that crossed OS focus. Touch waits for a
neutral snapshot, navigation uses its provider's context-reset contract, and
raw gamepads rearm only after neutral input. The motion accumulator is reset so
time spent in controls cannot become a camera jump. Only a `REDRAW` reply replays
the retained logical image. A paper host can restore the underlay itself and
return `CONFIGURATION_CHANGED` without causing a redundant presentation. A valid
`EXIT` reply, including redraw/configuration flags after selecting Home or
sleep, returns cleanly without reopening or retaining the foreground.

The current fixed-layout invocation continues to exit cleanly if responsive
geometry changes size, matching its prior geometry-change behavior. This work
does not add live resize support. A Runtime without an admitted resident host
keeps the ordinary invocation path and its existing controls-to-exit behavior.

### Source and native qualification

The actual Viewer, compatibility client, and pinned canvas qualification runs
**672 cases**: 48 scenarios across seven physical geometries, in normal and
AddressSanitizer/UndefinedBehaviorSanitizer builds. The matrix includes RGB
240×240, 410×502, 160×160, 320×180, and 502×410, plus MONO1 480×800 and 800×480.
Twenty-two resident scenarios cover full main-loop continuation, exact model/view
and pixel preservation, controls and policy, BUSY retries, held touch and raw
gamepad input, parsing/render deferral, continuous motion, clean exit, and
retained/invalid/reopen-failure custody. Clock-read failure during presentation
drain or a BUSY close retains unsettled custody instead of spinning against a
frozen deadline. All existing 26 scenarios remain in the
same matrix; 21 bounded image samples are retained with its results.

Local LeakSanitizer is unavailable under the execution environment's ptrace;
ASan and UBSan ran with leak detection disabled. The fixture's allocation and
capability ownership accounting remained enabled. The independent CI source
job enables LeakSanitizer on its supported runner.

| Target | Complete ELF bytes | SHA-256 |
| --- | ---: | --- |
| Shared resident Viewer 1.5.0, independently repeated | 65,924 | `b1606d60c381b5a6188f285dbc83c527ac847fa51a301aba597adea6c0ff2fd7` |
| Ordinary Viewer, reference and current source without the shared-only hook | 62,688 | `9b16c1d771283714d87b5e8bbb4a52495345db0e87ea8e525c5d0d09bb325f81` |

The native build verifies exact exported symbols, the descriptor's allocated
literal bytes `(1,16,2,0)`, complete source symbol evidence, absence of known
Quick Controls symbols, unchanged compiler dependency closure between repeats,
and the Runtime ELF structural validator. `test_viewer_frozen.py` builds both
the owning consolidation reference and current ordinary Viewer with the same
SDK, compiler, and legacy flags and compares the complete ELFs. Both use the
previously pinned GCC 8.4 compiler SHA-256
`732bebd44b70a21687ffa3ac5da55edc9b555080ad21cfd74503b2288a143d3f`.

The `resident-source` CI job does not depend on historical product archives.
The separate historical product reconstruction job retains its exact original
input requirements. Product adoption must pair the new binary and sidecar with
an actual resident-host policy and qualify the composed product; this source
increment does not relabel historical Viewer binaries as foreground clients.
Host endpoint tests and native ELF builds do not establish execution of target
instructions, hardware behavior, flashing, or product release.

## Retained local qualification

The [exact-source qualification](viewer-resident-20261213/qualification.json)
records the tested source and original ELF identity, with its full host, target,
ordinary-build comparison and negative-control receipts. The subsequent receipt
commit changes documentation only. Hosted checks, current product adoption and
physical testing remain separate results.

## Recovery of the original product inputs

The original Watch artifact returned HTTP 404 in the exact-head push and pull
request runs for `de09ac672104df3224afa6b897894341139a4a2b`. The successful
[previous owning run](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/actions/runs/46238034542)
retained all four original inputs, including the original Watch and Waveshare
ZIP bytes and both X4 inputs. The [retained input contract](viewer-retained-inputs.json)
pins its artifact ID, complete archive SHA-256 and size, source heads, receipt,
and every original input hash. These are the unchanged hashes required by both
the Viewer packager and product inspector.

`recover_viewer_inputs.py` verifies the live artifact and successful owning run
metadata, complete archive bytes, source records, original product receipt and
all four input files before publishing the input directory. It restores only
those originals. The current Viewer, canvas provider, product reconstruction,
and normal/sanitized Runtime admission gates still run from their pinned source.
The recovery receipt does not claim current source or resident product
qualification. Corrupt, expired, ambiguous or substituted evidence fails closed.

The retained source artifact expires on 2026-12-29. This correction preserves the
original inputs and recovery metadata in each new product artifact for 90 days;
it does not establish indefinite artifact retention or alter product authority.

## Watch capacity and the existing decoder boundary

With the recovered originals, the historical Watch pack reaches the required
SPIFFS reserve check and fails: the complete 65,924-byte Viewer leaves zero free
blocks in the original 5,570,560-byte store; two are required. Its previous
60,616-byte Viewer left exactly two. The [capacity and Runtime proof](viewer-resident-20261213/storage-capacity.json)
records this observed failure without relaxing the reserve or changing files,
routes, resident roles, firmware selection, or partition geometry.

The existing System `RTEIMG1` representation stores the same complete Viewer in
45,231 bytes. Changing only that stored representation leaves six free blocks
and recovers the exact canonical ELF. The selected old Watch Runtime
`0052d1fc42e9cfc82d626c5a247d460919c87935` reads those bytes as an ordinary file
and its ELF validator rejects them. The already qualified decoder Runtime
`712ecc3f894dba99d9c9638941778a82f5856b97` recovers the complete Viewer through
its actual file-image reader.

The reusable check pins the compiled Runtime dependency closures and uses the
owning reader/custody fixtures in both normal and sanitized modes:

```sh
python scripts/test_viewer_storage.py \
  --legacy-runtime /path/to/Runtime-0052 \
  --decoder-runtime /path/to/Runtime-712ecc \
  --system /path/to/System-with-image-envelope \
  --viewer-target /path/to/repeated-viewer-target \
  --output /path/to/new-viewer-storage-proof
```

Decoder tests include one-byte, 17-byte and 4096-byte reads of the actual Viewer,
raw/provider refusal, exact recovered bytes and custody failures. These checks
are not whole-product admission. Encoded delivery must use the existing
firmware-only raw-store clone, reboot/health confirmation, then encoded-cohort
upgrade protocol and actual stored-tree graph admission. The existing Home
cohort integration owns that continuation; this proof does not enable storage
encoding on the historical Viewer products.
