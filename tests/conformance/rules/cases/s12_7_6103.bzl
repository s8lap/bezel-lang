//! case: s12_7_6103
//! doc: spec
//! section: 12.7
//! title: a type test of a present Guid?, DateTime? or TimeSpan? against its own type is true
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`.
//! cites: 12.7, 7.2
//! expect: run
//! output: True
//!   True
//!   False
//!   True
//!   True
//! notes: Pins #7645: a present value-builtin carrier is an instance of its own type.
module Conf;
public class Program
  public static method Main()
    var gp: Guid? := Guid.Parse("11111111-2222-3333-4444-555555555555");
    Console.WriteLine(gp is Guid);
    Console.WriteLine(gp is Guid?);
    Console.WriteLine(gp is not Guid);
    var dp: DateTime? := new DateTime(2024, 6, 15);
    Console.WriteLine(dp is DateTime);
    var tp: TimeSpan? := TimeSpan.FromSeconds(5);
    Console.WriteLine(tp is TimeSpan);
  end Main;
end Program;
