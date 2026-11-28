//! case: l5_9877
//! doc: stdlib
//! section: 5
//! title: Aggregate over a source whose enumerator is a user interface extending IEnumerator<string>
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 28.9
//! expect: run
//! output: 1200
//! notes: Harvested from the #9837 review (r43-rev-c265-9837, probe p7_userenum). MyEn yields "zz"
//!   three times: 2 per element, 6 per pass; 200 passes give 1200.
module Conf;

public interface IMyEn: IEnumerator<string>
end IMyEn;

public class MyEn: IMyEn
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => "zz";
end MyEn;

public class Src: IEnumerable<string>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new MyEn();
  end GetEnumerator;
end Src;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var q := new Src();
      t := t + q.Aggregate(0, lambda(a, x) => a + x.Length);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
