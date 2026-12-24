// §9.8 *Field-name customization*: "A `serialized skip` component whose type
// is not defaultable (§17.11) is a compile error at the conformance
// declaration (the synthesized `Deserialize` would have no value to construct
// with)."
//
// The component here is a CLASS — a non-nullable reference type, and §17.11's
// table says a non-nullable reference type is not defaultable (`default(C)` is
// a compile error), so the synthesized `Deserialize` would have no value to
// reconstruct the component with. The rule's own remedy is the nullable form,
// which the sibling row
// sema_serialization_550__serialized_skip_removes_ineligible_component_spec_9_8.bzl
// pins as admitted.
//
// The corpus's own oracle says the same, in the rule line of
// tests/conformance/rules/cases/s9_8_0003.bzl: "a serialized skip component
// whose type is not defaultable is a compile error, so the remedy uses a
// nullable class-typed field".
//
// This row is RED on the pre-fix compiler: the program compiled with rc=0 and
// printed no diagnostic at all.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M; class C end C; record R(X: int, Obj: C serialized skip): ISerializable;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: record `R`: `serialized skip` on field `Obj` — `C` is not defaultable (§17.11)
