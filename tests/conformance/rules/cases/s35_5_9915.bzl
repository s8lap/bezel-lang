//! case: s35_5_9915
//! doc: spec
//! section: 35.5
//! title: an arm binding of a function payload is returned and called after the match
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 27.5
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p2_binding_returned). FC is a value-like
//!   choice: a function type is a runtime-managed payload and classification-neutral (35.4), so the arm
//!   binding `g` is a shared reference to the function value (35.5) and the call through it works on
//!   every iteration. Declined shape control: the binding outlives the match as a shared reference, so
//!   k(1) = 2 on each of the 200 calls: 400.
module Conf;

public choice FC
  A(f: (int) -> int),
  B;
end FC;

public class Program
  public static method Get(): (int) -> int
    var ch := FC.A(lambda(t: int) => t + 1);
    case ch of
      A(g) => do return g; end,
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
