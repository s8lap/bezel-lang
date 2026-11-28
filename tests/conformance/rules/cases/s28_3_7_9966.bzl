//! case: s28_3_7_9966
//! doc: spec
//! section: 28.3.7
//! title: a captured owned local read as an element of a local borrowing Array initializer is admitted
//! rule: Inside a closure, a captured owned binding — an owned local or `owned` parameter of the
//!   enclosing body — is uniformly in **borrow state**: reads borrow
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: run
//! stdout: 1
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, b04_borrow_array_local). Accepting twin of
//!   s28_3_7_9961: the target is a borrowing Array, so the read of the captured p is a borrow.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var p := new Pt(2);
    var f := lambda() => do
      var xs: Array<Pt> := [p];
      return xs.Count;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
