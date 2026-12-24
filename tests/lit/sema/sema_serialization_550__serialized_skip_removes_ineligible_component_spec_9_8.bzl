// Ported from tests/sema/serialization_synthesis_550_sema_test.cpp
//   (BEZEL_TEST sema_serialization_550, serialized_skip_removes_ineligible_component_spec_9_8).
//
// §9.8: "`serialized skip` interacts with the eligibility rule by *removing*
// its component from consideration: a field that would otherwise make the
// type ineligible … but is marked `serialized skip` does not disqualify the
// type."
//
// The component is `C?` — a NULLABLE class-typed field, which is the spec's
// stated remedy for the other half of the same rule ("A `serialized skip`
// component whose type is not defaultable (§17.11) is a compile error at the
// conformance declaration (the synthesized `Deserialize` would have no value to
// construct with)", §9.8 *Field-name customization*; §17.11's remedy is "make
// the component nullable (`C?`)"). The class-typed arm of that rule is pinned
// by the sibling row
// sema_serialization_550__serialized_skip_non_defaultable_component_rejected_spec_9_8_17_11.bzl.
//
// The eligibility rescue this row names is unchanged: `C?` is NOT admissible as
// a serialized component (a class is not), so the record would be ineligible
// without the skip — the skip removes the component from consideration and the
// conformance declaration stands.
//
// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M; class C end C; record R(X: int, Obj: C? serialized skip): ISerializable;

// NODIAG-NOT: error
// NODIAG-NOT: §
