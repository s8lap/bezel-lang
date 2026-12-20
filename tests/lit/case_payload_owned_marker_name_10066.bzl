// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10066 (§1.4, Appendix A.3 / B.1, v0.363) — the `owned` PAYLOAD MARKER
// used as a choice payload field's NAME is reported ONCE, AT the word.
//
// A.3's `CaseField ::= "owned"? Identifier ":" Type SerializedClause?
// EqualityClause?` admits an Identifier in the name slot, and Appendix B.1
// lists `owned` among the UNCONDITIONALLY reserved words. A marker is always
// followed by the name it marks, so a ':' DIRECTLY behind the word means the
// name slot begins AT the word — the same disambiguation the A.4 `FieldDecl`
// slot makes (#10147) and the A.4 `Param` / A.7 `LambdaParam` slots make
// (#9994).
//
// MEASURED pre-fix (bezelc 0.0.0): the generic "expected case payload field
// name" was reported AT the ':' (3:14) and named neither the word nor the
// slot.
module M;
public choice C
  Other(owned: int);
  // CHECK: :[[@LINE-1]]:9: `owned` is a reserved word and cannot be a case payload field name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected case payload field name
  // CHECK-NOT: expected ':' after case payload field name
  // CHECK-NOT: expected ')' to close choice case payload list
end C;
