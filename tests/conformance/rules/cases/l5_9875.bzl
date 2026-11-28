//! case: l5_9875
//! doc: stdlib
//! section: 5
//! title: Aggregate over a subclass of a user IEnumerable<string> takes the string element
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 28.9
//! expect: run
//! output: 1800
//! notes: Harvested from the #9837 review (r43-rev-c265-9837, probe p5_sub). Sub inherits SeqS's
//!   IEnumerable<string>. Three elements of length 3 add 9 per pass; 200 passes give 1800.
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

public class Sub: SeqS
  public constructor(v: string) base(v); end constructor;
end Sub;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var q := new Sub("abc");
      t := t + q.Aggregate(0, lambda(a, x) => a + x.Length);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
