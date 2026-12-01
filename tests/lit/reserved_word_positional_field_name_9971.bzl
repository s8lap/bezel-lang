// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9971 (§1.4, Appendix B.1 / A.3, v0.361) — a reserved word used as a
// POSITIONAL FIELD NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.3's
// `PositionalField ::= Identifier ":" Type` admits only an Identifier in the
// name slot.
//
// MEASURED pre-fix (r30-c1): the name slot is not an Identifier, so the
// generic "expected positional field name" was reported and the word was NOT
// consumed — the ':' and the type that follow were then read as the field's
// own syntax and FOUR follow-on errors followed ("expected ':' after
// positional field name", "expected type name", "expected ')' to close
// positional / primary-ctor list", "expected member visibility …"). This
// file produced FIVE error lines.
//
// Post-fix: ONE error, at the word.
//
// The field list is written across lines ONLY to host the CHECK directives
// below the line the word is on; A.3's production is the same either way
// (the lexer skips the newline).
module M;
record R(
  out: int
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a positional field name
  // CHECK-SAME: (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected positional field name
  // CHECK-NOT: expected ':' after positional field name
  // CHECK-NOT: expected type name
  // CHECK-NOT: expected ')' to close positional / primary-ctor list
);
