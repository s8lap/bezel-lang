//! case: s35_5_9918
//! doc: spec
//! section: 35.5
//! title: a choice local with a function payload is overwritten through a ref parameter
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 22.3
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p12_ref_pass). FC is a value-like choice:
//!   a function type is a runtime-managed payload and classification-neutral (35.4), so the arm binding
//!   `g` is a shared reference to the function value (35.5) and the call through it works on every
//!   iteration. Declined shape control: Swap overwrites the caller's ch with the payload-free case B (a
//!   true alias, 22.3), so the wildcard arm adds 1 on each of the 200 iterations: 200.
module Conf;

public choice FC
  A(f: (int) -> int),
  B;
end FC;

public class Program
  public static method Swap(ref c: FC)
    c := FC.B;
  end Swap;

  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      var ch := FC.A(lambda(t: int) => t + 1);
      Swap(ref ch);
      case ch of
        A(g) => acc := acc + g(2),
        _ => acc := acc + 1
      end case;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
