//! case: s28_3_1_9515
//! doc: spec
//! section: 28.3.1
//! title: a fresh source viewed as IEnumerable whose GetEnumerator does not throw is enumerated twice
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 0
//!   2800
//! notes: Harvested from the #9828 review (r43-rev-c269-9828, probe tempnew_t99). Non-throwing control: the
//!   source is never armed, Count() is 4 and Sum() is 1 + 2 + 3 + 4 = 10, so each iteration adds 14 (2800
//!   in all) and nothing is caught (t.N = 0). Base-green control.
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
        var v: IEnumerable<int> := new TSource(false);
        total := total + v.Count() + v.Sum();
      catch
        InvalidOperationException => t.Hit()
      end try;
    end for;
    Console.WriteLine(t.N.ToString());
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
