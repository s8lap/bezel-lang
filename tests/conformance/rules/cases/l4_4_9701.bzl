//! case: l4_4_9701
//! doc: stdlib
//! section: 4.4
//! title: an Array<bool?> built with a null fill holds null in every slot until it is assigned
//! rule: Count = size, every slot = fill (#1375);
//! cites: 4.4, 7.2
//! expect: run
//! output: False
//!   True
//!   True
//! notes: Harvested from rev-m121 (c1). The source looped 100 times for a leak hunt the corpus runner does
//!   not decide; one pass is kept. 
module Conf;
// trace: Array<bool?>(3, null): Count = 3 and every slot = fill = null. Slots 0 and 1 are then assigned false and true; slot 2 is still the fill, null. a[0]! is false (a present value, not null) and renders False; a[1]! renders True; `a[2] is null` is True.
public class Program
  public static method Main(): int
    using var a := new Array<bool?>(3, null);
    a[0] := false;
    a[1] := true;
    Console.WriteLine(a[0]!);
    Console.WriteLine(a[1]!);
    Console.WriteLine(a[2] is null);
    return 0;
  end Main;
end Program;
