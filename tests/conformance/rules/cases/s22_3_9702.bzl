//! case: s22_3_9702
//! doc: spec
//! section: 22.3
//! title: a ref argument narrowed non-null by a null test still selects the int? ctor
//! rule: **A bare variable names its declared location.** A `ref` or `out` argument that is a bare local or parameter (`ref a`, `out a`) names that variable's storage, so its static type at the `ref`/`out` position
//! cites: 22.3
//! expect: run
//! output: 20
//!   -1
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_3_9703_null_test_narrowed_ref).
module App; import System;
// trace: m is declared `int?` and holds 4; the `m <> null` test narrows it non-null inside the branch. §22.3's bare-variable paragraph says the static type at the `ref` position is the variable's DECLARED type and that no flow narrowing applies to it — neither §7.4's non-null narrowing nor §12.7's type narrowing. So the argument's type at the call is still `int?`, and only the `ref x: int?` overload is applicable: K := 20, and m becomes null, so `m ?? -1` reads -1. Had the narrowing applied, the `ref x: int` overload would have run instead.
public class E
  public K: int;
  public constructor(ref x: int) K := 10; x := 77; end constructor;
  public constructor(ref x: int?) K := 20; x := null; end constructor;
end E;
public class Program
  public static method Main(): int
    var m: int? := 4;
    if m <> null then
      Console.WriteLine(new E(ref m).K);
      Console.WriteLine(m ?? -1);
    end if;
    return 0;
  end Main;
end Program;
