# RF preprocessor stage provenance

The Utilities #123 ancestry contains three distinct token streams under the same
System Apps checkout. The lock records the raw legacy source, the reviewed
archival reconstruction, and the later native predecessor. Runs
[46223108349](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/actions/runs/46223108349)
and [46225347144](https://github.com/michaelrolphone-cmyk/RiscRTE-Utilities/actions/runs/46225347144)
independently recorded the same hashes for all nine Waterfall and Spectrum
profiles. In those runs the candidate matched the predecessor on all nine.

The independent provenance check rejects missing profiles, changed tokens, or
changed source pins. It runs even when the existing legacy parity check fails;
it cannot change that verdict. The raw historical and predecessor checks
are both still present and their mismatch remains visible. No deployable source,
package identity, or behavior is changed by this record. Exact stage attribution
does not establish behavioral equivalence or qualify physical RF and input.
