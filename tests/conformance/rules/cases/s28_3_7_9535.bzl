//! case: s28_3_7_9535
//! doc: spec
//! section: 28.3.7
//! title: move of the recipient of Stack.TryPop's out argument is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: reject
//! diagnostic: borrow
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe u9_stack_trypop_borrow; admitted by the pre-fix base, which then freed the element twice). Stack<Pt> is the borrowing stack (stdlib 4.14): TryPop hands back the reference it stored, a borrow of p, not an owned value.
//!   The owning twin is s28_3_7_9537.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    var s := new Stack<Pt>();
    using var p := new Pt(3);
    s.Push(p);
    var b: Pt? := null;
    var f := s.TryPop(out b);
    using var y := move b;
    sum += y!.v;
    Console.WriteLine(sum);
  end Main;
end Program;
