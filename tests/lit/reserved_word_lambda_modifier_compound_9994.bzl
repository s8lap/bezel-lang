// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9994 (§1.4, Appendix B.1 / A.7, v0.361) — the `out owned` MODIFIER
// COMBINATION in a LAMBDA PARAMETER swallows the second word, so the
// diagnostic names nothing about the reserved word.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `owned` among the
// unconditionally reserved words, and A.7's
// `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` admits only an
// Identifier in the name slot, while A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` — the set
// A.7's LambdaParam uses — makes `out owned` the only modifier compound
// (§22.3).
//
// MEASURED pre-fix (r30-c1): the modifier branch swallowed the compound's
// `owned`, so the name slot was left empty and the diagnostic pointed at the
// ':' behind the word — "expected lambda parameter name" — naming nothing
// about the reserved word. This file produced ONE error line, at the wrong
// token.
//
// The reading is AMBIGUOUS — the compound `out owned` with a MISSING name, or
// the modifier `out` with the reserved word `owned` as the NAME — and the
// COMPLETE production is the latter: `out` as the modifier, `owned` as the
// name and the ':' as A.7's optional annotation.
//
// Post-fix: ONE error, at the word (line 4, column 25).
module Probe.OutOwnedLambda;

public class Program
  public method F(): int
    var g := lambda(out owned: int) => 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `owned` is a reserved word and cannot be a lambda parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected lambda parameter name
    // CHECK-NOT: expected expression
    return 1;
  end F;
end Program;
