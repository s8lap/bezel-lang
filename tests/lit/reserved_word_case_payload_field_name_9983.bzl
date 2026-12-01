// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.3, v0.361) — a reserved word used as a
// CASE PAYLOAD FIELD NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.3's
// `CaseField ::= "owned"? Identifier ":" Type SerializedClause?
// EqualityClause?` admits only an Identifier in the name slot.
//
// MEASURED pre-fix (bezelc 0.0.0): the generic "expected case payload field
// name" was reported at the word and the word was NOT consumed — the ':' and
// the type that follow were then read as the field's own syntax and the
// follow-on errors followed.
//
// Post-fix: ONE error, at the word.
module M;
public choice C
  Other(out: int);
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a case payload field name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected case payload field name
  // CHECK-NOT: expected ':' after case payload field name
  // CHECK-NOT: expected ')' to close choice case payload list
end C;
