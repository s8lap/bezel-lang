//! case: s28_3_11_9989
//! doc: spec
//! section: 28.3.11
//! title: an `owned` formal takes the array temporary and the callee reads it
//! rule: A temporary that had already transferred
//! cites: 28.3, 28.3.11
//! expect: run
//! output: owned-count=2
//! notes: Harvested from the #10173 review (rev-m114, owned_formal_array_ctor_temp). Trace: `new Array<int>(2, 500)` is two elements of 500; the
//!     owned formal takes it, Count is 2. A caller discharge on top of the transfer would be a double free, which this row can only show as a crash.
module Conf;

public class Holder
  protected owned _a: Array<int>;
  public constructor(owned a: Array<int>) _a := a; end constructor;
  public method Count(): int => _a.Count;
end Holder;

public class Program
  public static method Main()
    var h := new Holder(new Array<int>(2, 500));
    Console.WriteLine("owned-count=" + h.Count().ToString());
  end Main;
end Program;
