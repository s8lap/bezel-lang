//! case: s20_9690
//! doc: spec
//! section: 20
//! title: an if-expression over two fresh objects is owned and is accepted at an owned parameter
//! rule: owned arms meet to owned
//! cites: 28.8, 28.3
//! expect: run
//! stdout: 1
//! issue: 9399
//! notes: Harvested from the #9399 review (r43-rev-c234-9399, probe ok_if_owned_arms, on a user class so the
//!   program runs). Admitting twin of s28_8_9694: both arms are `new W()`, which are owned, so the if
//!   expression is owned and Take receives and discharges it; exactly one arm runs. Trace: c is true, the
//!   selected W's M() returns 1.
module Conf;

public class W
  public method M(): int => 1;
end W;

public class Program
  public static method Take(owned w: W): int
    return w.M();
  end Take;

  public static method Main()
    var c := true;
    Console.WriteLine(Take((if c then new W() else new W())));
  end Main;
end Program;
