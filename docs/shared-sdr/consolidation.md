# Shared Waterfall source reconciliation

The adapter, source recipes, assembly and product qualification scripts, and
historical qualification documentation here come from Utilities PR #123,
commit `a6c33d75d616d56c9fe1889c8ae234c5079c4e5f`. Their presence does not
select them for shipping or replace the current Waterfall controller.

The explicit [current resident component](resident-current.md) now selects
the current controller, shared canvas and resident-only OS lifecycle through
its own build and qualification route. It preserves the historical recipes
and keeps source/component qualification separate from product adoption and
the remaining actual Home/canvas provider handoff boundary.

The original reconciliation CI job ran only the independent real canvas-provider and
owned-session contract, in normal and sanitizer modes. Historical product
qualification at the origin covered X4, T-Watch-S3 and Waveshare with one shared
Waterfall ELF; it is not evidence of candidate-head assembly, round Badge
support, or physical acceptance.

For historical product qualification, reconcile the native geometry, input, startup,
and rendering branches in `Apps/rf_application.inc` with its newer controller.
Do not replace that controller or its existing tests wholesale. Then run the
full controller and product admission jobs from the pinned historical workflow,
with the candidate checkout and original package-preservation checks, before
retiring the source PR.
