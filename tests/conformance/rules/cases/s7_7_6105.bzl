//! case: s7_7_6105
//! doc: spec
//! section: 7.7
//! title: a non-nullable left operand of ?? is the result and the right operand is not read
//! rule: the right operand must still be implicitly convertible to `T` or to `T?`, and the result
//!   type is `T`, the left never being null
//! cites: 7.7
//! expect: run
//! stdout: 5
//! notes: Non-nullable-left spelling beside #9575.
module Conf;
public class Program
  public static method Main()
    var x: int? := 5 ?? 6;
    Console.WriteLine(x ?? 0);
  end Main;
end Program;
