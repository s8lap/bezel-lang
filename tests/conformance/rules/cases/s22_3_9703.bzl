//! case: s22_3_9703
//! doc: spec
//! section: 22.3
//! title: an out argument of type int? selects the int? referent constructor
//! rule: **A bare variable names its declared location.** A `ref` or `out` argument that is a bare local or parameter (`ref a`, `out a`) names that variable's storage, so its static type at the `ref`/`out` position
//! cites: 22.3
//! expect: run
//! output: 20
//!   -1
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_3_9704_out_formal_narrowed). The `out` twin of s22_3_9702.
module App; import System;
// trace: m is declared `int?` and holds null. §22.3's bare-variable paragraph covers a `ref` OR an `out` argument that is a bare local: its static type at the position is the variable's declared type `int?`, and no flow narrowing applies to it. §22.3 admits no implicit conversion at the position, so only the `out x: int?` overload is applicable: K := 20, and m is written null, so `m ?? -1` reads -1. The `out x: int` overload would need the int? -> int narrowing.
public class E
  public K: int;
  public constructor(out x: int) K := 10; x := 77; end constructor;
  public constructor(out x: int?) K := 20; x := null; end constructor;
end E;
public class Program
  public static method Main(): int
    var m: int? := null;
    Console.WriteLine(new E(out m).K);
    Console.WriteLine(m ?? -1);
    return 0;
  end Main;
end Program;
