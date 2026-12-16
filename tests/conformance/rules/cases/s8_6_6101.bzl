//! case: s8_6_6101
//! doc: spec
//! section: 8.6
//! title: a ??= of an int into an Object? slot boxes the value
//! rule: When a value type is used where `Object` (or an interface implemented by the value type)
//!   is expected, the value is
//! cites: 7.7, 6.6, 17.4
//! expect: run
//! output: True
//!   5
//! notes: Pins #8595: the ??= arm boxes into the target slot.
module Conf;
public class Program
  public static method Main()
    var q: Object? := null;
    q ??= 5;
    Console.WriteLine(q is int);
    var back := q as int;
    Console.WriteLine(back ?? 0);
  end Main;
end Program;
