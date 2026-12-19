//! case: s12_7_9203
//! doc: spec
//! section: 12.7
//! title: boxed int, record and enum values are instances of their own types and as-test non-null
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`
//! cites: 12.7, 17.4, 8.6
//! expect: run
//! output: True
//!   True
//!   True
//!   True
//!   True
//!   True
//! issue: 10794
//! notes: Harvested from the #10794 review (rev-m104c, control other_boxable_value_types_are_untouched,
//!   base-green). A boxed value is an instance of its own type (§8.6), and `x as T` is non-null when
//!   the test succeeds (§12.7). Trace: six True. The control's original header expected False for the
//!   record and enum lines; that contradicts the §12.7 sentence and is not harvested.
module Conf;

public record Rec(v: int);
public enum E
  A, B;
end E;

public class Program
  public static method Main()
    var num: Object := 42;
    Console.WriteLine(num is int);
    Console.WriteLine((num as int) <> null);
    var r: Object := new Rec(7);
    Console.WriteLine(r is Rec);
    Console.WriteLine((r as Rec) <> null);
    var e: Object := E.A;
    Console.WriteLine(e is E);
    Console.WriteLine((e as E) <> null);
  end Main;
end Program;
