//! case: s28_3_7_9967
//! doc: spec
//! section: 28.3.7
//! title: a captured owned local assigned into a borrowing Array variable inside a closure is admitted
//! rule: Inside a closure, a captured owned binding — an owned local or `owned` parameter of the
//!   enclosing body — is uniformly in **borrow state**: reads borrow
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: run
//! stdout: 1
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, b06_assign_borrow_target). Accepting twin of
//!   s28_3_7_9964: the assigned target is a borrowing Array.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var p := new Pt(2);
    var f := lambda() => do
      var q := new Pt(1);
      var xs: Array<Pt> := [q];
      xs := [p];
      return xs.Count;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
