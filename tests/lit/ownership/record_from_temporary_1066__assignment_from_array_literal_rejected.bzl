// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// Ported from tests/ownership/record_from_temporary_1066_test.cpp
//   (BEZEL_TEST record_from_temporary_1066, assignment_from_array_literal_rejected).
//
// An assignment from a temporary is the same dangling borrow.

module M; record Bag(Items: Array<int>); record Pt(X: int, Y: int); class C public method Run(xs: Array<int>) var b := new Bag(xs); b := new Bag([1, 2]); end Run; end C;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: a borrow-bearing record may not be constructed from a temporary bound to its borrow-carrying field `Items` — the temporary is disposed at the end of the full expression, while the record's field keeps the borrow, wherever the construction stands (a dangling borrow, K8.4); bind the source to a named local whose scope outlives the record and pass that
// CHECK-SAME: (§9.7 / §28.3 borrow-lifetime rule)
