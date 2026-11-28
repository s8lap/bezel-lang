//! case: s28_8_9694
//! doc: spec
//! section: 28.8
//! title: an if-expression over two borrowed parameters passed to an owned parameter is rejected
//! rule: When a parameter is `owned`, the caller relinquishes ownership and may not use the argument after the call
//! cites: 28.8, 28.3, 20
//! expect: reject
//! diagnostic: borrow cannot be passed
//! issue: 9399
//! notes: Harvested from the #9399 review (r43-rev-c234-9399, probe p_borrow_params_if, the Wrap shape). p and
//!   q are plain (borrowed) parameters, so each arm is a borrow and the if expression is a borrow; it
//!   cannot be passed where an owned value is required. Admitting twin: s20_9690 (owned arms).
module Conf;

public class W
  public method M(): int => 1;
end W;

public class Program
  public static method Take(owned w: W): int
    return w.M();
  end Take;

  public static method Wrap(p: W, q: W, c: bool): int
    return Take((if c then p else q));
  end Wrap;

  public static method Main()
    using var a := new W();
    using var b := new W();
    Console.WriteLine(Wrap(a, b, true));
  end Main;
end Program;
