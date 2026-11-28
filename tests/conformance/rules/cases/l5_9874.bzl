//! case: l5_9874
//! doc: stdlib
//! section: 5
//! title: Aggregate over a user IEnumerable<string> accepts a lambda annotating either parameter
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 28.9
//! expect: run
//! output: 3600
//! notes: Harvested from the #9837 review (r43-rev-c265-9837, probe p4_annot). The three elements
//!   are "abc". The fold adds x.Length = 3 per element, so 9 per Aggregate call; two calls per
//!   pass (annotating `a: int`, then `x: string`) give 18; 200 passes give 3600.
module Conf;

public class EnS: IEnumerator<string>
  private _i: int := 0;
  private _v: string;
  public constructor(v: string) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
end EnS;

public class SeqS: IEnumerable<string>
  private _v: string;
  public constructor(v: string) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new EnS(_v);
  end GetEnumerator;
end SeqS;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var q := new SeqS("abc");
      t := t + q.Aggregate(0, lambda(a: int, x) => a + x.Length);
      t := t + q.Aggregate(0, lambda(a, x: string) => a + x.Length);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
