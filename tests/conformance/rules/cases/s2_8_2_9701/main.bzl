//! case: s2_8_2_9701
//! doc: spec
//! section: 2.8.2
//! title: an imported generic's lambda arguments infer exactly as at a same-module call
//! rule: Cross-module use of a public generic is not restricted relative to same-module use. ... An
//!   external instantiation behaves identically to a same-module instantiation of the same generic at
//!   the same arguments.
//! cites: 2.8.2, 14.5
//! expect: run
//! output: 31
//!   42
//!   42
//!   31
//!   31
//! notes: Harvested from rev-m114 (c11; review of r45-m114-lambda-infer-xmod-open, #10483 #10487).
//!   Multi-module: lib.bzl is module Lib (compiled -c), main.bzl imports it. Import-side shapes stay
//!   at int type arguments. The source also looped 200 times and printed a count; the corpus keeps
//!   one pass.
module App;
// trace: Each call is the same-module program (§2.8.2: cross-module use is not restricted relative to same-module use). a: Fwd<T, R>: phase 1 T := int (x); f: v int, v * 10 = int, R := int; g: r int, (r + 1).ToString() = string: g(f(3)) = (30 + 1).ToString() = "31". b: Id<T>: T := int (41); f: v + 1 is int = T, ok: 42.ToString() = "42". c: Box<int>.Map<R>: class T = int; f: v int, v * 2 = int, R := int; g: r.ToString(): g(f(21)) = "42". d: explicit <int, int>, no inference: "31". e: named f, g, x: lambda order f then g as in a: "31". Lines: 31, 42, 42, 31, 31.
import Lib;
public class Program
  public static method Main(): int
    var a := G.Fwd(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3);
    var b := G.Id(lambda(v) => v + 1, 41).ToString();
    var c := Box<int>.Map(lambda(v) => v * 2, lambda(r) => r.ToString(), 21);
    var d := G.Fwd<int, int>(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3);
    var e := G.Fwd(f := lambda(v) => v * 10, g := lambda(r) => (r + 1).ToString(), x := 3);
    Console.WriteLine(a);
    Console.WriteLine(b);
    Console.WriteLine(c);
    Console.WriteLine(d);
    Console.WriteLine(e);
    return 0;
  end Main;
end Program;
