//! case: s7_5_9941
//! doc: spec
//! section: 7.5
//! title: a null-conditional Add over an ICollection performs on a non-null receiver
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, stdlib 4.1
//! expect: run
//! output: 4
//! issue: 4704
//! notes: Harvested from the #8679 review (r43-rev-m164-8679, admitting probes of the #8679 family). stdlib 4.1 declares
//!   `Add` on ICollection<T> and Array<T> implements it, so `?.` over a non-null receiver performs the
//!   access (7.5). KNOWN DIVERGENCE (#4704, the #853 fence class): the compiler refuses the member through the
//!   polymorphic interface in codegen; no spec sentence refuses it. The #8679 fix changed only how many times
//!   that refusal is reported (once, not twice), which a corpus reject row cannot express.
module Conf;

public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: ICollection<int>? := a;
    c?.Add(4);
    Console.WriteLine(a.Count);
  end Main;
end Program;
