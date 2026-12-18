//! case: s14_5_8922
//! doc: spec
//! section: 14.5
//! title: the seed cast to the accumulator type is the explicit-cast remedy and folds at that type
//! rule: All bindings a type parameter receives — across arguments, lambda returns, and the target — must
//!   be the same type.
//! cites: 14.5, stdlib 5
//! expect: run
//! stdout: 15000000000
//! notes: Harvested from rev-m53 (#10635): the admitting twin of the int-seed/long-accumulator reject; the
//!   seed is cast so the two bindings agree.
module Conf;

public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var r := a.Aggregate(long(0), lambda(acc: long, x: int) => acc + 5000000000L);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
