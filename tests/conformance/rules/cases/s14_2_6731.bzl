//! case: s14_2_6731
//! doc: spec
//! section: 14.2
//! title: Math.Min, Math.Max and Math.Clamp at a non-nullable record that
//!   lists IComparable run
//! rule: a class or interface bound admits only non-nullable substitutions,
//!   as `where T: class` does
//! cites: 14.2, 14.5, 7.1
//! expect: run
//! output: 1
//!   2
//!   2
//! issue: 10471
//! notes: Harvested from the rev-m36 review (#10471).
module Conf;
public record Ver: IComparable<Ver>
  public M: int;
  public constructor(m: int) this.M := m; end constructor;
  public method CompareTo(other: Ver): int => this.M - other.M;
end Ver;
public class Program
  public static method Main(): int
    var a := new Ver(1);
    var b := new Ver(2);
    Console.WriteLine(Math.Min<Ver>(a, b).M);
    Console.WriteLine(Math.Max(a, b).M);
    Console.WriteLine(Math.Clamp<Ver>(new Ver(9), a, b).M);
    return 0;
  end Main;
end Program;
