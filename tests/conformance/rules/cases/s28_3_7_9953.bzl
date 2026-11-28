//! case: s28_3_7_9953
//! doc: spec
//! section: 28.3.7
//! title: the consume as a constructor argument inside a closure is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9715
//! notes: Harvested from the #9715 review (u10_ctor_arg). Constructor-argument arm of the same consume.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Hold
  public owned items: OwningArray<Pt>;
  public n: int;
  public constructor(xs: owned OwningArray<Pt>) this.items := xs; this.n := 1; end constructor;
end Hold;

public class Program
  public static method Main()
    var p := new Pt(8);
    var f := lambda() => new Hold([p]).n;
    Console.WriteLine(f());
  end Main;
end Program;
