//! case: s2_8_2_9703
//! doc: spec
//! section: 2.8.2
//! title: ten imported generic call shapes with lambdas print what one module prints
//! rule: An external instantiation behaves identically to a same-module instantiation of the same generic
//!   at the same arguments.
//! cites: 2.8.2, 14.5
//! expect: run
//! stdout: 6 5 107 8 12 True 4 10 36 30
//! notes: Harvested from rev-m114 (c14; review of r45-m114-lambda-infer-xmod-open, #10483 #10487).
//!   Multi-module (lib.bzl module Lib2, imported by main.bzl); int type arguments only, as the
//!   imported-generic surface requires. The source looped 100 times; one pass is kept.
module App;
// trace: Each call is read as in one module (§2.8.2). a: Apply, T := int, 5 + 1 = 6. f: Fold, T := int, A := int, f(seed 0, x 5) = 0 + 5 = 5. p: Pipe, R := int from v + 100: 107. t: Two, R := int (3 + 1 = 4), S := int: 4 * 2 = 8. o: Opt, default k unused: 4 * 3 = 12. TryIt: `ok := f(4)` = 4 > 3 = True, returns x = 4: ok = True, tr = 4. n: Nest, f's body is a nested lambda `() => v * 5` typed against the enclosing return position `() -> R` (§14.5: its inferred type () -> int unifies R := int): f(2)() = 10. gu: Gen<int>(9).Using: 9 * 4 = 36. gc: Chain, R := int: (9 + 1) * 3 = 30. Line: "6 5 107 8 12 True 4 10 36 30".
import Lib2;
public class Program
  public static method Main(): int
    var a := U.Apply(5, lambda(v) => v + 1);
    var f := U.Fold(5, 0, lambda(acc, v) => acc + v);
    var p := U.Pipe(7, lambda(v) => v + 100);
    var t := U.Two(3, lambda(v) => v + 1, lambda(r) => r * 2);
    var o := U.Opt(4, lambda(v) => v * 3);
    var ok := false;
    var tr := U.TryIt(4, lambda(v) => v > 3, out ok);
    var n := U.Nest(2, lambda(v) => lambda() => v * 5);
    using var g := new Gen<int>(9);
    var gu := g.Using(lambda(v) => v * 4);
    var gc := g.Chain(lambda(v) => v + 1, lambda(r) => r * 3);
    Console.WriteLine(a.ToString() + " " + f.ToString() + " " + p.ToString() + " " + t.ToString() + " " + o.ToString() + " " + ok.ToString() + " " + tr.ToString() + " " + n.ToString() + " " + gu.ToString() + " " + gc.ToString());
    return 0;
  end Main;
end Program;
