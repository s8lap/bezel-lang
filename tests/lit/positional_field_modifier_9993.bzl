// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9993 (§22.3, Appendix A.3, v0.361) — a parameter MODIFIER written in a
// POSITIONAL-FIELD slot yields ONE diagnostic, AT the modifier, naming the
// rule, with no cascade.
//
// §22.3 lists `ref`, `out`, `out owned` and `owned` as the PARAMETER
// modifiers, and Appendix A.3's `PositionalField ::= Identifier ":" Type`
// admits no modifier at all: §28.1's list of the positions `owned` may appear
// in does not include a record's positional field (§9.7 — a record carries no
// disposal obligation), and `ref` / `out` are §22.3's parameter modifiers,
// which a field is not. So the word the author wrote there is the modifier
// they tried to write, not the name they meant.
//
// MEASURED pre-fix (r30-c1 + #9971): the #9971 path reported "`owned` is a
// reserved word and cannot be a positional field name (§1.4, Appendix B.1);
// rename it" — the wrong CAUSE, and a remedy the author cannot follow — and
// FIVE follow-on errors followed ("expected ':' after positional field name",
// "expected ')' to close positional / primary-ctor list", two "expected member
// visibility …", "expected 'end'"). This file produced SIX error lines.
//
// Post-fix: ONE error, at the modifier, and the "reserved word" wording is
// gone.
//
// The field list is written across lines ONLY to host the CHECK directives
// below the line the word is on; A.3's production is the same either way
// (the lexer skips the newline).
module M;
record Session(
  owned Log: Object
  // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `owned` is a parameter modifier and a positional field takes no modifier
  // CHECK-SAME: (§22.3, Appendix A.3); drop it
  // CHECK-NOT: reserved word
  // CHECK-NOT: expected positional field name
  // CHECK-NOT: expected ':' after positional field name
  // CHECK-NOT: expected type name
  // CHECK-NOT: expected ')' to close positional / primary-ctor list
  // CHECK-NOT: expected member visibility
);
