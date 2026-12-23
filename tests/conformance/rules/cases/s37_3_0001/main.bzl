//! case: s37_3_0001
//! doc: spec
//! section: 37.3
//! title: z?.Dispose() on an owned collection returned by an imported method runs the element destructor
//! rule: the `x?.Dispose()` / `x!.Dispose()` spellings
//! cites: 7.5, 2.8
//! expect: run
//! output: dtor I
//!   end
//! issue: 11279
//! notes: issue 11279
module App;
import System;
import Lib;
public class Program
  public static method Main(): int
    var z := C.MakeA();
    z?.Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
