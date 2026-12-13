//! case: s22_3_9700
//! doc: spec
//! section: 22.3
//! title: a ref argument of type int? selects the int? referent constructor
//! rule: **Exact referent type.** The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3
//! expect: run
//! output: 20
//!   -1
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_3_9701_decl_order_three). Declaration-order twin: the same three overloads with the `int?` one declared THIRD.
module App; import System;
// trace: m is declared `int?` and holds null, so at the `ref` position its static type is `int?` — §22.3's bare-variable paragraph. §22.3's exact-referent-type rule admits no §5.1 conversion at a `ref` argument, so only the `ref x: int?` overload is applicable; that overload sets K := 20 and writes null into m, so `m ?? -1` reads -1. The `ref x: int` overload would need the int? -> int narrowing, which no implicit conversion admits.
public class E
  public K: int;
  public constructor(ref x: int) K := 10; x := 77; end constructor;
  public constructor(ref x: string) K := 30; end constructor;
  public constructor(ref x: int?) K := 20; x := null; end constructor;
end E;
public class Program
  public static method Main(): int
    var m: int? := null;
    Console.WriteLine(new E(ref m).K);
    Console.WriteLine(m ?? -1);
    return 0;
  end Main;
end Program;
