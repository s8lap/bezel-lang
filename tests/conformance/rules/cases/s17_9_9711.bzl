//! case: s17_9_9711
//! doc: spec
//! section: 17.9
//! title: nameof over a type path naming a built-in instance property yields the rightmost identifier
//! rule: For a dotted expression, the result is the rightmost identifier.
//! cites: 17.9
//! expect: run
//! output: Year
//!   Length
//!   Elapsed
//! notes: Harvested from the #9541 review (r43-rev-c238-9541, probe s04). 17.9's own example is
//!   nameof(BankAccount.Deposit), an instance member named through its type. nameof names the
//!   identifier and reads no value, so the #9541 refusal of the type-path read must not reach it.
module Conf;

import System.Diagnostics;

public class Program
  public static method Main()
    Console.WriteLine(nameof(DateTime.Year));
    Console.WriteLine(nameof(StringBuilder.Length));
    Console.WriteLine(nameof(Stopwatch.Elapsed));
  end Main;
end Program;
