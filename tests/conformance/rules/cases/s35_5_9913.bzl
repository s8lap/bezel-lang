//! case: s35_5_9913
//! doc: spec
//! section: 35.5
//! title: a choice with a function payload matched by a case expression
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 19.1
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p13_is_test_and_expr_case). FC is a
//!   value-like choice: a function type is a runtime-managed payload and classification-neutral (35.4),
//!   so the arm binding `g` is a shared reference to the function value (35.5) and the call through it
//!   works on every iteration. The case expression yields g(2) = 3 for the case A, so 3 per iteration,
//!   600 over 200.
module Conf;

public choice FC
  A(f: (int) -> int),
  B;
end FC;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var ch := FC.A(lambda(t: int) => t + 1);
      var r := (case ch of A(g) => g(2), _ => 0);
      acc := acc + r;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
