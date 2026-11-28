//! case: s28_3_7_9961
//! doc: spec
//! section: 28.3.7
//! title: a closure that stores a captured owned local in a local owning array initializer is rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, u08_inferred_owning_init; the #9724 repro,
//!   filed by the #9715 review as u04). The marker-free literal element store is the K3.1 consume of
//!   p; p is captured, so the closure may not consume it. s28_3_7_9950 is the call-argument spelling
//!   of the same consume; the accepting twin is s28_3_7_9966 (a borrowing Array target).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var p := new Pt(2);
    var f := lambda() => do
      var xs: OwningArray<Pt> := [p];
      using var h := move xs;
      return h.Count;
    end;
    Console.WriteLine(f());
  end Main;
end Program;
