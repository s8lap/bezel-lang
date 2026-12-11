//! case: s26_5_9723
//! doc: spec
//! section: 26.5
//! title: an extension member on a built-in type supplies the name
//! rule: If the receiver's type declares no instance member of that name, the compiler searches the
//!   current module and all imported modules
//! cites: 26.5
//! expect: run
//! stdout: 7
//! notes: Harvested from rev-m86-ff1 (rf05_extension_member_on_builtin_admit; #10530, fixed on r30-c1 by
//!   a091273df and d8973dfea). Admitting twin of s26_5_9720..9703.
module Conf;
// trace: Stopwatch declares no instance member `Frob`, so the compiler searches the current module's extension blocks: the extension on Stopwatch supplies `Frob`, which returns 7.
import System.Diagnostics;
public extension Stopwatch
  public method Frob(): int => 7;
end extension;
public class Program
  public static method Main(): int
    var sw := new Stopwatch();
    Console.WriteLine(sw.Frob().ToString());
    return 0;
  end Main;
end Program;
