// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9994 (§1.4, Appendix B.1 / A.4, v0.361) — the `out owned` MODIFIER
// COMBINATION in a PARAMETER LIST swallows the second word, so the
// diagnostic names nothing about the reserved word.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `owned` among the
// unconditionally reserved words, and A.4's
// `Param ::= ParamModifiers? Identifier ":" Type` admits only an Identifier in
// the name slot, while A.4's `ParamModifiers ::= "ref" | "out" "owned"? |
// "owned" | "scoped"` makes `out owned` the only modifier compound (§22.3).
//
// MEASURED pre-fix (r30-c1): the modifier branch swallowed the compound's
// `owned`, so the name slot was left empty, the ':' that A.4's
// `Identifier ":" Type` requires was read as the name, and the diagnostic
// pointed at THAT ':' — "expected parameter name" — naming nothing about the
// reserved word. This file produced ONE error line, at the wrong token.
//
// The reading is AMBIGUOUS — the compound `out owned` with a MISSING name, or
// the modifier `out` with the reserved word `owned` as the NAME — and the
// COMPLETE production is the latter: `out` as the modifier, `owned` as the
// name and the ':' as A.4's name slot.
//
// Post-fix: ONE error, at the word (line 3, column 23).
module Probe.OutOwnedParam;

public class Program
  public method F(out owned: int)
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `owned` is a reserved word and cannot be a parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected parameter name
    // CHECK-NOT: expected expression
  end F;
end Program;
