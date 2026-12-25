//! case: s5_1_6606
//! doc: spec
//! section: 5.1
//! title: an inline array conforms to no interface, so it does not convert to one
//! rule: a type to an interface it implements or conforms to: classes
//!   by declaration or inheritance
//!   ([§11.2](#sec-interface-declaration), including the
//!   compiler-generated `IDisposable`,
//!   [§37.1](#sec-the-idisposable-contract)); records and enums by
//!   declaration ([§9.6](#sec-records-and-inheritance),
//!   [§10.5](#sec-restrictions)), boxing; primitives by the
//!   compiler-provided conformances
//!   ([§11.8](#sec-static-interface-members)), boxing. ... inline
//!   arrays are not class types and do not implement interfaces
//! cites: 5.1, 15.1.2
//! expect: reject
//! diagnostic: conforms
module Conf;
// trace: An inline array is not a class type and implements no interface, so there is no conversion from [3]int to IEnumerable<int>: a compile error at the conversion site.
import System.Collections.Generic;

public class Program
  public static method Main()
    var ia: [3]int := [1, 2, 3];
    var e: IEnumerable<int> := ia;
  end Main;
end Program;
