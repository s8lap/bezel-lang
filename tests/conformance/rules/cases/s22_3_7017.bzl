//! case: s22_3_7017
//! doc: spec
//! section: 22.3
//! title: a function value with a `ref` parameter cannot be called without `ref`
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 22.3, 27.1
//! expect: reject
//! diagnostic: ref
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row i01). The modifier is
//!   part of the function type, so the call-site marker rule of 22.3 governs a
//!   call through the value exactly as it governs a call to a method.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int) => do x := x + 1; return x; end;
    var a := 7;
    Console.WriteLine(g(a).ToString());
    return 0;
  end Main;
end Program;
