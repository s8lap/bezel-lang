//! case: s8_6_6102
//! doc: spec
//! section: 8.6
//! title: a plain assignment of an int into an Object? slot boxes the value
//! rule: When a value type is used where `Object` (or an interface implemented by the value type)
//!   is expected, the value is
//! cites: 7.7
//! expect: run
//! stdout: True
//! notes: Positive twin of the ??= boxing case (#8595): the two spellings agree.
module Conf;
public class Program
  public static method Main()
    var q: Object? := null;
    q := 5;
    Console.WriteLine(q is int);
  end Main;
end Program;
