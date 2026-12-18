//! case: l5_7910
//! doc: stdlib
//! section: 5
//! title: an Aggregate over a double seed and a double written accumulator folds at the double width
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 14.5
//! expect: run
//! stdout: 6
//! notes: Harvested from rev-m53 (#10635): the double arm of the same family; a double 6.0 renders as 6
//!   (stdlib §2.18 shortest round-trip).
module Conf;

public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var r := a.Aggregate(0.0, lambda(acc: double, x: int) => acc + x);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
