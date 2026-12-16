//! case: s12_7_6104
//! doc: spec
//! section: 12.7
//! title: a boxed Guid answers true to is Guid and a string in an Object does not
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`.
//! cites: 12.7, 8.6
//! expect: run
//! output: True
//!   True
//!   False
//! notes: Boxed control for #7645: the descriptor-chain path the fix does not touch.
module Conf;
public class Program
  public static method Main()
    var og: Object := Guid.Parse("11111111-2222-3333-4444-555555555555");
    Console.WriteLine(og is Guid);
    Console.WriteLine(og is Guid?);
    var os: Object := "hello";
    Console.WriteLine(os is Guid);
  end Main;
end Program;
