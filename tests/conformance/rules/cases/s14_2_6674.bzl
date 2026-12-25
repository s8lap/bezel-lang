//! case: s14_2_6674
//! doc: spec
//! section: 14.2
//! title: a class conforms to IDisposable without listing it
//! rule: T is a class that lists I (or any interface extending I) in
//!   its inheritance clause, that inherits from a class which
//!   conforms to I, or that conforms implicitly — every class
//!   conforms to `IDisposable` without listing it
//!   ([§37.1](#sec-the-idisposable-contract)). ... a type to an
//!   interface it implements or conforms to: classes by
//!   declaration or inheritance
//!   ([§11.2](#sec-interface-declaration), including the
//!   compiler-generated `IDisposable`,
//!   [§37.1](#sec-the-idisposable-contract)); records and enums by
//!   declaration ([§9.6](#sec-records-and-inheritance),
//!   [§10.5](#sec-restrictions)), boxing; primitives by the
//!   compiler-provided conformances
//!   ([§11.8](#sec-static-interface-members)), boxing.
//! cites: 14.2, 5.1, 37.1
//! expect: run
//! stdout: ok
module Conf;
// trace: Every class conforms to IDisposable without listing it; the conversion of a class instance to IDisposable is admitted and the program prints ok.

public class C
end C;

public class Program
  public static method Main()
    using var d: IDisposable := new C();
    Console.WriteLine("ok");
  end Main;
end Program;
