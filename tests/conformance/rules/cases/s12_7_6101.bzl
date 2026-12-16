//! case: s12_7_6101
//! doc: spec
//! section: 12.7
//! title: a ??= of a string into an Object? slot stores the string itself
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`.
//! cites: 7.7, 8.6
//! expect: run
//! stdout: True
//! notes: Reference-typed twin of the #8595 boxing case: a string is not boxed.
module Conf;
public class Program
  public static method Main()
    var o: Object? := null;
    o ??= "sub";
    Console.WriteLine(o is string);
  end Main;
end Program;
