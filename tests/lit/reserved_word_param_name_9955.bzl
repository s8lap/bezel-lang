// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9955 (§1.4, Appendix B.1, v0.361) — a reserved word used as a
// PARAMETER NAME yields ONE diagnostic, AT the word, and no cascade.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words, and A.4's
// `Param ::= ParamModifiers? Identifier ":" Type` admits only an Identifier
// in the name slot.
//
// MEASURED pre-fix (r30-c1): the parameter-MODIFIER branch swallowed the word
// (A.4's ParamModifiers are `ref` / `out owned?` / `owned`), so the name slot
// was left empty, the ':' that A.4's `Identifier ":" Type` requires was read
// as the name, and the diagnostic pointed at THAT ':' — "expected parameter
// name" — while the body's use of the name cascaded behind it ("expected
// expression"). This file produced TWO error lines.
//
// Post-fix: ONE error, at the word (line 5, column 27).
module Probe.OutName;

public class Program
  private static method P(out: string)
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved word and cannot be a parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected parameter name
    // CHECK-NOT: expected expression
    Console.WriteLine(out);
  end P;

  public static method Main()
    P("x");
  end Main;
end Program;
