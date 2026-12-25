//! case: s14_2_6673
//! doc: spec
//! section: 14.2
//! title: the string class conforms to the enumeration interface it lists
//! rule: a type to an interface it implements or conforms to: classes
//!   by declaration or inheritance
//!   ([§11.2](#sec-interface-declaration), including the
//!   compiler-generated `IDisposable`,
//!   [§37.1](#sec-the-idisposable-contract)); records and enums by
//!   declaration ([§9.6](#sec-records-and-inheritance),
//!   [§10.5](#sec-restrictions)), boxing; primitives by the
//!   compiler-provided conformances
//!   ([§11.8](#sec-static-interface-members)), boxing. ... T is a
//!   class that lists I (or any interface extending I) in its
//!   inheritance clause, that inherits from a class which conforms
//!   to I, or that conforms implicitly
//! cites: 14.2, 5.1, 9.6
//! expect: run
//! stdout: ok
module Conf;
// trace: String lists IEnumerable<char> in its inheritance clause, so string conforms to IEnumerable<char>; the conversion is admitted and the program prints ok.
import System.Collections.Generic;

public class Program
  public static method Main()
    var e: IEnumerable<char> := "abc";
    Console.WriteLine("ok");
  end Main;
end Program;
