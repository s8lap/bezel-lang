//! case: s35_5_9917
//! doc: spec
//! section: 35.5
//! title: a choice local with a function payload is reassigned before the match
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 21.2
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p5_reassign). FC is a value-like choice:
//!   a function type is a runtime-managed payload and classification-neutral (35.4), so the arm binding
//!   `g` is a shared reference to the function value (35.5) and the call through it works on every
//!   iteration. Declined shape control: ch is reassigned to A(t + 2) and, for even i, to B. The 100 odd
//!   values of i match A and add g(2) = 4: 400.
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
      ch := FC.A(lambda(t: int) => t + 2);
      if i mod 2 = 0 then
        ch := FC.B;
      end if;
      case ch of
        A(g) => acc := acc + g(2),
        _ => acc := acc
      end case;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
