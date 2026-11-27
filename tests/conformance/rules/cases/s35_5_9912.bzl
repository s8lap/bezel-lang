//! case: s35_5_9912
//! doc: spec
//! section: 35.5
//! title: a choice with two function payloads and sibling cases, each matched
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 19.2
//! expect: run
//! stdout: 2200
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p8_two_fn_and_other_case). FC is a
//!   value-like choice: a function type is a runtime-managed payload and classification-neutral (35.4),
//!   so the arm binding `g` is a shared reference to the function value (35.5) and the call through it
//!   works on every iteration. Per iteration: a selects X, adding f(1) + h(1) = 2 + 3 = 5; b selects Y,
//!   adding 5; c selects Z, adding 1; 11 per iteration, 2200 over 200.
module Conf;

public choice F2
  X(f: (int) -> int, h: (int) -> int),
  Y(n: int),
  Z;
end F2;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var a := F2.X(lambda(t: int) => t + 1, lambda(t: int) => t + 2);
      var b := F2.Y(5);
      var c := F2.Z;
      case a of
        X(f, h) => acc := acc + f(1) + h(1),
        Y(n) => acc := acc + n,
        Z => acc := acc
      end case;
      case b of
        X(f, h) => acc := acc + f(1),
        Y(n) => acc := acc + n,
        Z => acc := acc
      end case;
      case c of
        X(f, h) => acc := acc + f(1),
        Y(n) => acc := acc + n,
        Z => acc := acc + 1
      end case;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
