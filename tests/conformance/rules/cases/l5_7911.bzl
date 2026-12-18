//! case: l5_7911
//! doc: stdlib
//! section: 5
//! title: an Aggregate over a record seed and a record written accumulator folds the record
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 14.5
//! expect: run
//! stdout: 4 6
//! notes: Harvested from rev-m53 (#10635): the record arm; the seed and the accumulator are the same
//!   record type.
module Conf;

public record Pt(x: int, y: int);

public class Program
  public static method Main(): int
    var a: Array<Pt> := [new Pt(1, 2), new Pt(3, 4)];
    var r := a.Aggregate(new Pt(0, 0), lambda(acc: Pt, p: Pt) => new Pt(acc.x + p.x, acc.y + p.y));
    Console.WriteLine($"{r.x} {r.y}");
    return 0;
  end Main;
end Program;
