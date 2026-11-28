//! case: s28_3_7_9607
//! doc: spec
//! section: 28.3.7
//! title: move of a local bound from Math.Min over class operands is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4
//! expect: reject
//! diagnostic: borrow
//! issue: 9711
//! notes: Harvested from the #9711 review (new/n07). Stdlib 2.2 declares Math.Min<T>(a: T, b: T): T where T: IComparable<T>,
//!   an unmarked bare-type-parameter return, so the result is a borrow whose source is the arguments (28.3.4).
//!   The accepting twin is s28_3_7_9611 (the same borrow is only read).
module Conf;

public class Pt: IComparable<Pt>
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  public pure method CompareTo(other: Pt): int return v - other.v; end CompareTo;
end Pt;

public class Program
  public static method Main()
    using var a := new Pt(1);
    using var c := new Pt(2);
    var b := Math.Min<Pt>(a, c);
    using var y := move b;
    Console.WriteLine(y.v);
  end Main;
end Program;
