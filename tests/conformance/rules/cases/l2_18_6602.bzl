//! case: l2_18_6602
//! doc: stdlib
//! section: 2.18
//! title: the same, for a primitive
//! rule: The primitive and temporal types are intrinsically
//!   formattable (they behave as conforming implementations
//!   without declaring the interface)
//! cites: 2.18, 5.1
//! expect: run
//! stdout: ok
module Conf;
// trace: int is a primitive type and is intrinsically formattable, so it converts to IFormattable without declaring the interface; the program prints ok.

public class Program
  public static method Main()
    var f: IFormattable := 42;
    Console.WriteLine("ok");
  end Main;
end Program;
