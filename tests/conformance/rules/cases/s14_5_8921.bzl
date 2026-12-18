//! case: s14_5_8921
//! doc: spec
//! section: 14.5
//! title: a lambda returning long where the seed binds int gives TAccum two bindings and is
//!   rejected
//! rule: All bindings a type parameter receives — across arguments, lambda returns, and the target — must
//!   be the same type.
//! cites: 14.5, stdlib 5
//! expect: reject
//! diagnostic: cannot be bound to both
//! notes: Harvested from rev-m53 (#10635, fix on r30-c1): the issue repro. The admitting twins are the
//!   long/long case and the cast remedy (the neighbouring Aggregate rows).
module Conf;

public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var r := a.Aggregate(0, lambda(acc: long, x: int) => acc + 5000000000L);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
