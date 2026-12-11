//! case: l4_4_9706
//! doc: stdlib
//! section: 4.4
//! title: an Array<T?> built with a fill over an imported record and enum holds that fill in every slot
//! rule: Count = size, every slot = fill (#1375);
//! cites: 4.4, 7.2, 2.8.2
//! expect: run
//! output: True
//!   2
//!   3
//!   1
//!   True
//! notes: Harvested from rev-m121 (c8). The source looped 100 times for a leak hunt the corpus runner does
//!   not decide; one pass is kept. Multi-module: lib.bzl is module Lib (compiled -c), main.bzl
//!   imports it.
module App;
// trace: a: Lib builds Array<Pt?>(3, null): slot 1 = null, True. b: Array<Pt?>(3, Pt(1, 2)): slot 2 = Pt(1, 2), Y = 2 prints 2. c: Array<Pt?>(2, Pt(3, 4)): slot 1 = Pt(3, 4), X = 3. d: Array<Col?>(2, Col.Blue): slot 1 = Blue, the default underlying values are 0, 1, 2 in declaration order from zero (§10.1), so int(Blue) = 1. e: Array<Col?>(2, null): slot 1 is null, True. Lines: True, 2, 3, 1, True.
import Lib;
public class Program
  public static method Main(): int
    using var a := Util.MkNull();
    using var b := Util.MkVal();
    using var c := new Array<Pt?>(2, new Pt(3, 4L));
    using var d := new Array<Col?>(2, Col.Blue);
    using var e := new Array<Col?>(2, null);
    Console.WriteLine(a[1] is null);
    Console.WriteLine(b[2]!.Y);
    Console.WriteLine(c[1]!.X);
    Console.WriteLine(int(d[1]!));
    Console.WriteLine(e[1] is null);
    return 0;
  end Main;
end Program;
