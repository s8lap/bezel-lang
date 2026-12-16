//! case: s12_7_6102
//! doc: spec
//! section: 12.7
//! title: a type test of a null Guid?, DateTime? or TimeSpan? carrier against its own type is false
//! rule: `x is T?` has the answer of `x is T` and narrows as it does — `false` at `null`, a type
//!   test matching no absent value
//! cites: 12.7, 19.5, 7.2
//! expect: run
//! output: False
//!   False
//!   True
//!   False
//!   False
//! notes: Base-green half of the #7645 pair (null carrier).
module Conf;
public class Program
  public static method Main()
    var gn: Guid? := null;
    Console.WriteLine(gn is Guid);
    Console.WriteLine(gn is Guid?);
    Console.WriteLine(gn is not Guid);
    var dn: DateTime? := null;
    Console.WriteLine(dn is DateTime);
    var tn: TimeSpan? := null;
    Console.WriteLine(tn is TimeSpan);
  end Main;
end Program;
