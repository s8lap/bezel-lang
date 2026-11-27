//! case: s35_5_9914
//! doc: spec
//! section: 35.5
//! title: a choice with a function payload whose lambda reads the receiver `this`
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 27.5
//! expect: run
//! stdout: 2400
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p14_instance_capture_this). FC is a
//!   value-like choice: a function type is a runtime-managed payload and classification-neutral (35.4),
//!   so the arm binding `g` is a shared reference to the function value (35.5) and the call through it
//!   works on every iteration. The lambda reads this.Base (10), so g(2) = 12 per iteration, 2400 over
//!   200.
module Conf;

public choice FC
  A(f: (int) -> int),
  B;
end FC;

public class Box
  public Base: int := 10;
  public method Run(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var ch := FC.A(lambda(t: int) => t + this.Base);
      case ch of
        A(g) => acc := acc + g(2),
        _ => acc := acc
      end case;
    end for;
    return acc;
  end Run;
end Box;

public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.Run());
    return 0;
  end Main;
end Program;
