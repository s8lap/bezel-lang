//! case: s26_5_9604
//! doc: spec
//! section: 26.5
//! title: an extension over Object reaches Console.Out and a TextWriter-typed local
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 8.1
//! expect: run
//! stdout: 10
//! notes: Harvested from rev-m77 (rev_m77_b; #10521). TextWriter is an abstract class whose base
//!   type is Object.
module Conf;
// trace: w is a TextWriter and Console.Out has static type TextWriter; neither declares a member
//   Xyz, so rule 2 searches the extension blocks on TextWriter, its base types (Object) and
//   interfaces; extension Object supplies Xyz returning 5 at each call. 5 + 5 = 10 printed.
import System.IO;
public extension Object
  public method Xyz(): int => 5;
end;
public class Program
  public static method Main(): int
    var w: TextWriter := Console.Out;
    Console.WriteLine(w.Xyz() + Console.Out.Xyz());
    return 0;
  end Main;
end Program;
