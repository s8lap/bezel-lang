//! case: s28_3_1_9513
//! doc: spec
//! section: 28.3.1
//! title: an explicit GetEnumerator call on a fresh source viewed as IEnumerable that throws is caught
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 200
//!   0
//! notes: Harvested from the #9828 review (r43-rev-c269-9828, probe explicitge_t2, rewritten as an armed-from-
//!   construction source). Rewritten so the verdict does not depend on how many times an implementation
//!   calls GetEnumerator: the source is armed (GetEnumerator raises InvalidOperationException) from
//!   construction. v.GetEnumerator() raises, so no enumerator is bound, t.N = 200 and total stays 0.
//!   LEAK-ONLY on base.
module Conf;

public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;

public class TSource: IEnumerable<int>
  private _armed: bool;
  public constructor(armed: bool) _armed := armed; end constructor;
  public method Arm() _armed := true; end Arm;
  public method Ping(): int
    return 1;
  end Ping;
  public method GetEnumerator(): owned IEnumerator<int>
    if _armed then throw new InvalidOperationException("boom"); end;
    return new TEnum();
  end GetEnumerator;
end TSource;

public class Tally
  private _n: int := 0;
  public constructor() end constructor;
  public method Hit() _n := _n + 1; end Hit;
  public property N: int => _n;
end Tally;

public class Program
  public static method Main(): int
    using var t := new Tally();
    var total := 0;
    for var i in 0 ..< 200 do
      try
        var v: IEnumerable<int> := new TSource(true);
        using var en := v.GetEnumerator();
        while en.MoveNext() do
          total := total + en.Current;
        end while;
      catch
        InvalidOperationException => t.Hit()
      end try;
    end for;
    Console.WriteLine(t.N.ToString());
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
