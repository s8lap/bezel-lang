//! case: l5_9873
//! doc: stdlib
//! section: 5
//! title: Aggregate over a user IEnumerable<Pt> gives the fold the record element
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 28.9
//! expect: run
//! output: 3000
//! notes: Harvested from the #9837 review (r43-rev-c265-9837, probe p1_record). Each pass folds
//!   three elements Pt(2, 3): the accumulator type is int (seed 0) and the fold adds p.x + p.y
//!   = 5 per element, so 15 per pass; 200 passes give 3000.
module Conf;

public record Pt(x: int, y: int);

public class EnR: IEnumerator<Pt>
  private _i: int := 0;
  private _v: Pt;
  public constructor(v: Pt) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: Pt => _v;
end EnR;

public class SeqR: IEnumerable<Pt>
  private _v: Pt;
  public constructor(v: Pt) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<Pt>
    return new EnR(_v);
  end GetEnumerator;
end SeqR;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var s := new SeqR(new Pt(2, 3));
      t := t + s.Aggregate(0, lambda(a, p) => a + p.x + p.y);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
