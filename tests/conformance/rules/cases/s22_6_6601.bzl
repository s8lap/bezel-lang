//! case: s22_6_6601
//! doc: spec
//! section: 22.6
//! title: the overload that takes a TimeSpan takes the argument the program passes
//! rule: Applicability over the (substituted) signatures: parameter
//!   types under the implicit conversions
//!   ([§5.1](#sec-implicit-conversions)) and the `ref`/`out`
//!   modifiers — this section. ... Delay(duration: TimeSpan,
//!   token: CancellationToken := CancellationToken.None): Task;
//! cites: 22.6, 6.7, 5.1
//! expect: run
//! stdout: compiled
module Conf;
// trace: The argument is a TimeSpan, so the TimeSpan overload of Delay is the applicable candidate under the implicit conversions; the call is admitted and the program prints compiled.
import System;
import System.Threading.Tasks;

public class Program
  public static method Main()
    var d := TimeSpan.FromMilliseconds(200);
    var t := Task.Delay(d);
    Console.WriteLine("compiled");
  end Main;
end Program;
