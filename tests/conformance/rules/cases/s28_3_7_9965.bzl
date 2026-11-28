//! case: s28_3_7_9965
//! doc: spec
//! section: 28.3.7
//! title: a nested lambda inside a closure that stores the outer closure's captured owned local is
//!   rejected
//! rule: assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every
//!   other owned-consuming use of it are compile errors
//! cites: 28.3.7, 28.3.1, 15.4
//! expect: reject
//! diagnostic: captured owned binding
//! issue: 9724
//! notes: Harvested from the #9724 review (r43-rev-c189-9724, u11_nested_lambda_capture_outer_owned). p is
//!   captured through two closure levels; the inner body is where the consume sits. Base: SEGV.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var p := new Pt(2);
    var f := lambda() => do
      var g := lambda() => do
        var xs: OwningArray<Pt> := [p];
        using var h := move xs;
        return h.Count;
      end;
      return g();
    end;
    Console.WriteLine(f());
  end Main;
end Program;
