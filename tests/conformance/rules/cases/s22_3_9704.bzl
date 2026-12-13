//! case: s22_3_9704
//! doc: spec
//! section: 22.3
//! title: a ref argument at a field location of type int? selects the int? ctor
//! rule: **A bare variable names its declared location.** A `ref` or `out` argument that is a bare local or parameter (`ref a`, `out a`) names that variable's storage, so its static type at the `ref`/`out` position
//! cites: 22.3
//! expect: run
//! output: 20
//!   -1
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_3_9709_ref_to_field).
module App; import System;
// trace: The argument is `ref b.F`, not a bare variable, so §22.3's bare-variable paragraph does not govern it; that paragraph says it governs the bare variable only, and that a chain rooted at a narrowed variable reads its root and the location it names is typed by its final hop. The final hop is the field F, whose declared type is `int?`. §22.3 admits no implicit conversion at the position, so only the `ref x: int?` overload is applicable: K := 20, and F becomes null, so `b.F ?? -1` reads -1. The `ref x: int` overload would need the int? -> int narrowing.
public class Box
  public F: int?;
end Box;
public class E
  public K: int;
  public constructor(ref x: int) K := 10; x := 77; end constructor;
  public constructor(ref x: int?) K := 20; x := null; end constructor;
end E;
public class Program
  public static method Main(): int
    var b := new Box();
    b.F := 4;
    Console.WriteLine(new E(ref b.F).K);
    Console.WriteLine(b.F ?? -1);
    return 0;
  end Main;
end Program;
