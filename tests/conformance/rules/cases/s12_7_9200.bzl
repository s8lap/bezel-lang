//! case: s12_7_9200
//! doc: spec
//! section: 12.7
//! title: a boxed string, int, record and enum are each not an instance of Range<int>
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`
//! cites: 12.7, 8.6
//! expect: run
//! output: False
//!   False
//!   False
//!   False
//! issue: 10794
//! notes: Harvested from the #10794 review (rev-m104c, control non_range_carriers_are_not_ranges,
//!   base-green). A value type reaching an Object location is boxed (§8.6) and the box is an instance
//!   of its own type only. Trace: none of the four is a Range<int>, so four False.
module Conf;

public record Rec(v: int);
public enum E
  A, B;
end E;

public class Program
  public static method Main()
    var s: Object := "s";
    var i: Object := 42;
    var r: Object := new Rec(7);
    var e: Object := E.A;
    Console.WriteLine(s is Range<int>);
    Console.WriteLine(i is Range<int>);
    Console.WriteLine(r is Range<int>);
    Console.WriteLine(e is Range<int>);
  end Main;
end Program;
