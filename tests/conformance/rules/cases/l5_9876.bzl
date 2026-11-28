//! case: l5_9876
//! doc: stdlib
//! section: 5
//! title: Aggregate over a class implementing IFoo and IEnumerable<string> takes the string element
//! rule: public method Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum;
//! cites: 5, 28.9
//! expect: run
//! output: 1200
//! notes: Harvested from the #9837 review (r43-rev-c265-9837, probe p6_both). Both's element is "zz"
//!   three times: 2 per element, 6 per pass; 200 passes give 1200.
module Conf;

public interface IFoo
  method Foo(): int;
end IFoo;

public class EnS: IEnumerator<string>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => "zz";
end EnS;

public class Both: IFoo, IEnumerable<string>
  public constructor() end constructor;
  public method Foo(): int return 1; end Foo;
  public method GetEnumerator(): owned IEnumerator<string>
    return new EnS();
  end GetEnumerator;
end Both;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var q := new Both();
      t := t + q.Aggregate(0, lambda(a, x) => a + x.Length);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
