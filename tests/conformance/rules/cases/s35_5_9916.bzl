//! case: s35_5_9916
//! doc: spec
//! section: 35.5
//! title: an arm binding of a function payload is captured by a returned lambda
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 27.5
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p3_binding_captured). FC is a value-like
//!   choice: a function type is a runtime-managed payload and classification-neutral (35.4), so the arm
//!   binding `g` is a shared reference to the function value (35.5) and the call through it works on
//!   every iteration. Declined shape control: the returned lambda captures the shared reference g, so
//!   k(1) = g(1) + 1 = 3 on each of the 200 calls: 600.
module Conf;

public choice FC
  A(f: (int) -> int),
  B;
end FC;

public class Program
  public static method Get(): (int) -> int
    var ch := FC.A(lambda(t: int) => t + 1);
    case ch of
      A(g) => do return lambda(t: int) => g(t) + 1; end,
      _ => do return lambda(t: int) => t; end
    end case;
  end Get;

  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var k := Get();
      acc := acc + k(1);
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
