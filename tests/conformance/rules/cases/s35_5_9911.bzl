//! case: s35_5_9911
//! doc: spec
//! section: 35.5
//! title: a choice with a function payload matched in an arm that throws
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references
//!   (`string`/runtime-managed payloads)
//! cites: 35.5, 35.4, 21.9
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9628 review (r43-rev-c136-9628, p7_throw_in_arm). FC is a value-like
//!   choice: a function type is a runtime-managed payload and classification-neutral (35.4), so the arm
//!   binding `g` is a shared reference to the function value (35.5) and the call through it works on
//!   every iteration. ch is always the case A, so the arm that throws is selected on every call of T
//!   and each of the 200 calls is caught: 200.
module Conf;

public choice FC
  A(f: (int) -> int),
  B;
end FC;

public class Program
  public static method T(): int
    var ch := FC.A(lambda(t: int) => t + 1);
    case ch of
      A(g) => do throw new Exception("arm"); end,
      _ => do return 0; end
    end case;
    return 1;
  end T;

  public static method Main(): int
    var acc := 0;
    var caught := 0;
    for var i in 0 ..< 200 do
      try
        acc := acc + T();
      catch
        Exception => do caught := caught + 1; end,
      end try;
    end for;
    Console.WriteLine(caught);
    return 0;
  end Main;
end Program;
