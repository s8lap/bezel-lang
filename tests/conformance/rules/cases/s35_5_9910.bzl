//! case: s35_5_9910
//! doc: spec
//! section: 35.5
//! title: a choice with a function payload matched under break and continue
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 21.5
//! expect: run
//! stdout: 490
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p6_break_continue). FC is a value-like
//!   choice: a function type is a runtime-managed payload and classification-neutral (35.4), so the arm
//!   binding `g` is a shared reference to the function value (35.5) and the call through it works on
//!   every iteration. The for loop matches the arm for the 100 values of i in 0..150 that are not
//!   multiples of 3, adding g(2) = 3 each (300), and breaks at i = 151; the while loop matches the 95
//!   odd j in 1..189, adding g(1) = 2 each (190), and breaks at j = 191. 300 + 190 = 490.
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
      if i mod 3 = 0 then continue; end if;
      if i = 151 then break; end if;
      case ch of
        A(g) => acc := acc + g(2),
        _ => acc := acc
      end case;
    end for;
    var j := 0;
    while j < 200 do
      j := j + 1;
      var c2 := FC.A(lambda(t: int) => t * 2);
      if j mod 2 = 0 then continue; end if;
      if j = 191 then break; end if;
      case c2 of
        A(g) => acc := acc + g(1),
        _ => acc := acc
      end case;
    end while;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
