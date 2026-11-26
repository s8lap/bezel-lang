//! case: s12_9_9906
//! doc: spec
//! section: 12.9
//! title: Concat accepts an Array<string> argument on an Array<string?> receiver
//! rule: while `IEnumerable<string>` to `IEnumerable<string?>`
//! cites: 12.9, 5, 7.1
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9451 review (a13_nullable_elem). The receiver fixes T to string?; the argument is an
//!   IEnumerable<string>, which converts to IEnumerable<string?> (a nullable view, admitted under out).
//!   Trace: the receiver holds one null, the argument two strings: 3. Refused mirror: s12_9_9907.
module Conf;

public class Program
  public static method Main()
    var a := new Array<string?>();
    a.Add(null);
    var b := new Array<string>();
    b.Add("x");
    b.Add("y");
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
