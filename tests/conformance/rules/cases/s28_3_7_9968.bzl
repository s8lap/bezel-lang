//! case: s28_3_7_9968
//! doc: spec
//! section: 28.3.7
//! title: a captured borrowed parameter in a local borrowing Array initializer inside a closure is
//!   admitted
//! rule: Inside a closure, a captured owned binding — an owned local or `owned` parameter of the
//!   enclosing body — is uniformly in **borrow state**: reads borrow
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: run
//! stdout: 1
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, b08_borrow_param_capture). q is a borrowed
//!   parameter, so the captured-owned-binding rule does not apply.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method G(q: Pt): int
    var f := lambda() => do
      var xs: Array<Pt> := [q];
      return xs.Count;
    end;
    return f();
  end G;
  public static method Main()
    var p := new Pt(2);
    Console.WriteLine(Program.G(p));
  end Main;
end Program;
