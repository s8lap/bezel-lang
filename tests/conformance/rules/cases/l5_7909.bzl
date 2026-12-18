//! case: l5_7909
//! doc: stdlib
//! section: 5
//! title: an Aggregate over a long seed and a long written accumulator folds at the long width
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 14.5
//! expect: run
//! stdout: 15000000000
//! notes: Harvested from rev-m53 (#10635, fix on r30-c1): the issue family, where the seed and the written
//!   accumulator AGREE at long, so the fold must run at 64 bits.
module Conf;

public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var r := a.Aggregate(0L, lambda(acc: long, x: int) => acc + 5000000000L);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
