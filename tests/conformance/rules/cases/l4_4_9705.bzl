//! case: l4_4_9705
//! doc: stdlib
//! section: 4.4
//! title: an Array<int?> built with an int? variable as its fill holds that value in every slot
//! rule: Count = size, every slot = fill (#1375);
//! cites: 4.4, 7.2
//! expect: run
//! stdout: 9
//! notes: Harvested from rev-m121 (c6). The source looped 100 times for a leak hunt the corpus runner does
//!   not decide; one pass is kept. An admitting twin of the other rows: the fill is already a
//!   nullable carrier.
module Conf;
// trace: x = 9; every slot = fill = 9, so a[2]! is 9 and prints 9.
public class Program
  public static method Main(): int
    var x: int? := 9;
    using var a := new Array<int?>(3, x);
    Console.WriteLine(a[2]!);
    return 0;
  end Main;
end Program;
