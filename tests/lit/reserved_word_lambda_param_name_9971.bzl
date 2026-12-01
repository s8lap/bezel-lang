// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9971 (§1.4, Appendix B.1 / A.7, v0.361) — a reserved word used as a
// LAMBDA PARAMETER NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.7's
// `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` admits only an
// Identifier in the name slot.
//
// MEASURED pre-fix (r30-c1): `out` is ALSO one of A.7's FuncParamMods, so
// the modifier branch swallowed the word before the name slot was read: the
// name slot was left empty and the diagnostic pointed at the ':' BEHIND the
// word — "expected lambda parameter name" — naming nothing about the
// reserved word. This file produced ONE error line, at the wrong token.
//
// Post-fix: ONE error, at the word (line 4, column 21).
module M;
class C
  public method F(): int
    var g := lambda(out: int) => 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a lambda parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected lambda parameter name
    // CHECK-NOT: expected expression
    return 1;
  end F;
end C;
