// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.4, v0.361) — a reserved word used as a
// FIELD NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.4's
// `FieldDecl ::= Visibility "static"? ("owned" | "scoped")? "readonly"?
// EqualityClause? Identifier ":" Type (":=" Expression)? ";"` admits only an
// Identifier in the name slot.
//
// MEASURED pre-fix (bezelc 0.0.0): the name slot is not an Identifier, so the
// generic "expected field name or member kind keyword" was reported at the
// word and the word was NOT consumed — the ':' and the type that follow were
// then read as the field's own syntax and THREE follow-on errors followed
// ("expected member visibility … or member-kind keyword …"). This file
// produced FOUR error lines.
//
// Post-fix: ONE error, at the word.
module M;
public class C
  public out: int;
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a field name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected field name or member kind keyword
  // CHECK-NOT: expected member visibility
end C;
