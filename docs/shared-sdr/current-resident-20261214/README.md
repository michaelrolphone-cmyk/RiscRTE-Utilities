# Measured current Waterfall component checkpoint

The tested implementation is `9154b70b694645ffa9b83c3b6df507eea6d1e474`, tree
`39ea6e7a5944ea95c60c2b227f1b814ef80f8741`. This directory records the clean
native and host component result, independent review and retained failures.
The [qualification receipt](qualification.json) indexes each copied receipt
and log by SHA-256; its original absolute paths identify where it was observed.

| Boundary | Observed result |
| --- | --- |
| Native complete repeat | Both original and compact identical; compact 244,876 B, original 387,364 B |
| Current controller and actual canvas | 144 scenarios and 6 binding/custody binaries pass, normal and ASan/UBSan |
| Original custody and no app Quick | Unchanged System gate passes with the full original |
| Selected Runtime ELF admission | Original and compact pass in both modes; missing import, unsafe state and corrupt header reject |
| Actual Runtime shell and policy | 108 cases pass across normal and sanitized runs |
| Independent component review | Accepted; 10 focused canvas runs, 6 contracts and 4 target admissions rerun |
| Current/predecessor controller equality | All 9 profiles equal; existing behavior and storage guards pass |
| Default historical literal comparison | Failed as expected; mismatch remains a separate preserved verdict |
| Frozen stage hash replay | Failed locally; immutable hashes unchanged; complete environment attribution unproved |
| Actual Home/provider integration and product adoption | Unqualified in this component checkpoint; separate System correction required |

The first development compactor was correctly rejected by the existing
original-custody gate. Both the failure and the approved replacement evidence
are retained. The original symbol table was not inferred from a compact ELF.

The successful canvas tests use actual canvas/controller code and resident
callback doubles. They do not execute an actual Home sheet against the same
provider instance. Capture stops at the existing launch guard; returning from
Controls preserves the model, and Start explicitly resumes capture. No device
installation, emulator, physical acceptance or whole-catalog completion is
claimed. See [the source design and exact pins](../resident-current.md).
