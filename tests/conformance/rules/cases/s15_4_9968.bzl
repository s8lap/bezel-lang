//! case: s15_4_9968
//! doc: spec
//! section: 15.4
//! title: a lambda's own owned parameter stored into a local owning array is a consume the lambda owns
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.7, 22.3
//! expect: run
//! stdout: 1
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, b10_lambda_owned_param). The owned parameter
//!   is the lambda's own, not a binding of the enclosing body, so it is not a captured owned binding
//!   and the store consumes it.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var f := lambda(owned q: Pt) => do
      var xs: OwningArray<Pt> := [q];
      using var h := move xs;
      return h.Count;
    end;
    Console.WriteLine(f(new Pt(4)));
  end Main;
end Program;
