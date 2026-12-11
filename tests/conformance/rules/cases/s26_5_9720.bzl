//! case: s26_5_9720
//! doc: spec
//! section: 26.5
//! title: an unknown member called inside an interpolation hole is a compile error at the name
//! rule: the access names no member and is a compile error at the name, the diagnostic naming the
//!   receiver's static type
//! cites: 26.5, 18.5
//! expect: reject
//! diagnostic: Zz
//! notes: Harvested from rev-m86-ff1 (rf01_interp_hole_unknown_member_reject; #10530, fixed on r30-c1 by
//!   a091273df and d8973dfea). 
module Conf;
// trace: Stopwatch (stdlib 8.1) declares no instance member `Zz` and the program declares no extension on it, so neither rule 1 nor the extension search supplies the name: the access names no member and is a compile error at `Zz`. The outcome is the same for every member access on a value, the one in an interpolation hole included.
import System.Diagnostics;
public class Program
  public static method Main()
    var sw := new Stopwatch();
    Console.WriteLine($"x {sw.Zz()} y");
  end Main;
end Program;
