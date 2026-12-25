//! case: l2_18_6601
//! doc: stdlib
//! section: 2.18
//! title: an inferred temporal is intrinsically formattable
//! rule: The primitive and temporal types are intrinsically
//!   formattable (they behave as conforming implementations
//!   without declaring the interface)
//! cites: 2.18, 5.1
//! expect: run
//! stdout: ok
module Conf;
// trace: DateTime is a temporal type and is intrinsically formattable, so it converts to IFormattable without declaring the interface; the program prints ok.
import System;

public class Program
  public static method Main()
    var d := DateTime.Parse("2020-01-01");
    var f: IFormattable := d;
    Console.WriteLine("ok");
  end Main;
end Program;
