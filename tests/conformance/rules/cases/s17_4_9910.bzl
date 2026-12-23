//! case: s17_4_9910
//! doc: spec
//! section: 17.4
//! title: as ExceptionInfo recovers a record boxed in an Object
//! rule: the boxed `Object`-or-interface input is unboxed to the value type if
//!   compatible
//! cites: 31.4, 8.6
//! expect: run
//! stdout: True
//! issue: 11228
//! notes: issue 11228
module Conf;
import System;
public class Program
  public static method Main(): int
    var o: Object := new ExceptionInfo("T", "M", "S");
    var a := o as ExceptionInfo;
    Console.WriteLine(a <> null);
    return 0;
  end Main;
end Program;
