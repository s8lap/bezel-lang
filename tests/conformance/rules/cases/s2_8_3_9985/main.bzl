//! case: s2_8_3_9985
//! doc: spec
//! section: 2.8.3
//! title: an imported public record named Guid is the library's type in every signature position
//! rule: A type is identified program-wide by its declaring module name
//! cites: 2.8.3
//! expect: run
//! output: 41\nhi\n42\nhi\n41\n5\n8\n3\nFalse
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: every Guid is Lib.Guid: 41, hi, 42, hi, 41, 5, 8, 3, and records 5 and 41 differ.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
import Lib;
public class C
  public static method Main(): int
    using var h := new Lib.H();
    var g := h.Get();
    Console.WriteLine(g.X);
    Console.WriteLine(g.Name);
    Console.WriteLine(h.Take(g));
    Console.WriteLine(h.P.Name);
    Console.WriteLine(h.F.X);
    var k := Lib.H.Make(5);
    Console.WriteLine(k.X);
    Console.WriteLine(Lib.H.App(lambda(z) => z.X));
    var o := Lib.H.Opt(true);
    Console.WriteLine(o?.X ?? -1);
    Console.WriteLine(k = g);
    return 0;
  end Main;
end C;
