# Utility controller consolidation

The integration starts from main at `7dbeca01`. [The source list](sources.json)
records the original twenty review heads, tree IDs and common ancestors. This
includes the original #123 head before the combined commit. Keep those commits
in the Git history when merging. A squash would lose the lineage.

## Reproduce a review

Use a full clone with the combined commit checked out. The inventory compares
each change against the current tree, including file modes and renamed copies.

```sh
python3 scripts/check_utility_consolidation.py --inventory build/utility-paths.json
```

To recover an entire original experiment, select its review number in
`sources.json` and use the recorded head, for example for #101:

```sh
source=$(python3 -c 'import json; print(next(r["head"] for r in json.load(open("docs/consolidation/sources.json"))["pull_requests"] if r["pr"] == 101))')
git worktree add --detach ../utilities-review-101 "$source"
```

This recovers the original controller, scripts, evidence, workflows, manifests
and pins together. A different current path in the inventory calls for a
comparison with that tree. It does not establish equivalence or a new release.

## How conflicts were resolved

| Reviews | Active behavior and retained variants |
| --- | --- |
| #41, #44, #45, #46 | Keep the paper apps, visual-only and native UTC profiles alongside the tagged alarm interface and sleep ticket handling. Retain the current service's additional retry and facade contracts. |
| #49, #50, #53, #56 | Keep the current Contexts service, paper and shared editors, and temporal detection. Use the bounded summary validators in the service and resident Waterfall. Compare them with the original full-example validators using the differential fixture. Earlier renderer diagnostics and versioned editor harnesses remain paired with their original SDKs. |
| #51, #57, #100 | Retain touchpad gesture support, physical geometry and display-readiness handling. A queued release of a sampled Buttons contact now ends that hold without generating a duplicate tap. Exercise the FT6336U queue and the real charging and power controllers. Keep earlier T039 package recipes on their original source pins. |
| #52 | Retain the catalog's handling of busy storage. Run the cold-load capacity, budget refusal and slow-scan sleep tests against a Runtime with the busy result defined. |
| #54, #67 | Keep the Scanner's current cleanup and geometry paths. Add the opt-in shared editor checkpoint and exit policy. The X4 replay explicitly selects its deployed color fallback and alias compilation profile, checks the exact policy-off ELF and compares host pixels. Current scene and Watch builds keep their own dimensions. |
| #55, #100 | Keep the newer scene, alarm-control preference, clock-edit and headless clients together. The earlier standalone scene composer and control bindings are available from their respective source trees. |
| #65, #66 | Apply idempotent sensor selection, bounded scene work and coalesced saves to the 0.3.0 controller, preserving missing-provider diagnostics and the four current geometries. The opt-in OBD Test variant keeps its own settings and trip directories and the existing 0.2.4 identity. Building this test identity does not grant it storage. The separate 0.2.0 executable replay stays frozen. |
| #68, #101 | Keep current audio storage retention and the native neural checkpoint guard. Exercise repeated-label retry and capture, pause, save and discard while a candidate model is training. The original T040 qualification and native release recipes remain bound to their reviewed inputs. |
| #101, #123 | Layer the labeled-capture checks onto the current resident Waterfall implementation. Preserve the shared SDR source recovery, the full resident controller and the independent historical RF and Audio parity checks. |

## RF profile boundaries

The current resident builder stages six includes from the checked-in RF
controller using [the identity changes](../../Apps/shared_sdr/labeled-identity.patch).
The staging helper checks SHA-256 before and after the patch. Both the target
build and the synthetic IQ fixture enable `PORTABLE_RF_LABELED_CAPTURE`.
The resident startup test uses those exact staged sources. Review both digests
when changing a pinned include. The nonresident parity profiles still compile
the original sources, including the literal storage and checkpoint paths.

Stored fingerprints cannot represent every RF metadata field. The labeled
profile rejects new ambiguous captures, invalidates stale comparisons and
binds retries to the original receiver settings. This does not recover missing
metadata for old observations. Synthetic input, host simulations and target
ELF checks provide software evidence only. No physical capture, release
publication or device installation is implied.
