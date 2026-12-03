# Calculator host profile parity

Run python3 tests/test_calculator_profile_parity.py with a C11 compiler (CC
may override cc). The runner fails on compilation, assertion, timeout or any
state/result mismatch. It builds in a temporary directory and leaves no binaries.

One unmodified Apps/calculator.c includes the current shared Nova controller,
native color geometry, paper hit-testing/input helper and arithmetic core.
Watch 240x240 and Waveshare 410x502/502x410 use native geometry from the existing
scripts/test_calculator_native.py fixture sizes. X4 uses the 480x800 paper grid
in Apps/calculator_paper.inc and utility_paper.h. Touch uses down/release samples;
buttons use right/confirm/neutral edges through the actual controller.
Both input paths are exercised on each geometry as host capability fixtures,
not claims that every physical board exposes both input devices.

The runner extracts arithmetic sequences and expected values from
tests/calculator_core_failures.c and separately executes that complete regression,
including tools, errors and arithmetic oracles. After every UI calculation key it
compares all numeric/controller state against the core and rebuilds geometry,
renders at another size, restores geometry, and verifies the state is unchanged.
Results are compared across every profile and input path.

calculator_profile_stubs contains only host provider interfaces and draw sinks.
It does not replace calculator arithmetic, event dispatch, layout, hit-testing,
native touch cancellation or paper edge filtering. It does not test raster pixels,
the external System Apps adapter, physical input timing, installed ELFs or release
qualification. The existing full adapter tests remain separate.

Badge ABI/profile status is unknown: Apps/calculator.json requires the portable
ABI and display/touch capabilities, but this checkout contains no Badge admission
receipt. Lack of attached hardware is not used as evidence of unsupported ABI.
The JSON report records this limitation and exact hashes of the exercised sources.
