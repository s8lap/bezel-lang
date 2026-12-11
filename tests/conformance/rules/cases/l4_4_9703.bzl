//! case: l4_4_9703
//! doc: stdlib
//! section: 4.4
//! title: an Array<Record?> built with a record fill holds that record in every slot
//! rule: Count = size, every slot = fill (#1375);
//! cites: 4.4, 7.2
//! expect: run
//! stdout: 5
//! notes: Harvested from rev-m121 (c3). The source looped 100 times for a leak hunt the corpus runner does
//!   not decide; one pass is kept. 
module Conf;
// trace: Every slot = fill = R(4, 5): a[2] is a present value, `!` yields it, its Y is 5L and renders 5.
public record R(X: int, Y: long);
public class Program
  public static method Main(): int
    using var a := new Array<R?>(3, new R(4, 5L));
    Console.WriteLine(a[2]!.Y);
    return 0;
  end Main;
end Program;
