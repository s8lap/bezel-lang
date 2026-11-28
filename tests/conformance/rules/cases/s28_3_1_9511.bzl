//! case: s28_3_1_9511
//! doc: spec
//! section: 28.3.1
//! title: a user generic source viewed as IEnumerable whose GetEnumerator throws is caught
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11, 14.2
//! expect: run
//! output: 200
//!   0
//! notes: Harvested from the #9828 review (r43-rev-c269-9828, probe gen_t1). Rewritten so the verdict does not
//!   depend on how many times an implementation calls GetEnumerator: the source is armed (GetEnumerator
//!   raises InvalidOperationException) from construction. Count() raises in every iteration (t.N = 200)
//!   and total stays 0. LEAK-ONLY on base.
module Conf;

public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: T => _v;
end GEn;

public class Gen<T>: IEnumerable<T>
  private _v: T;
  private _armed: bool;
  public constructor(v: T, armed: bool) _v := v; _armed := armed; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _armed then throw new InvalidOperationException("boom"); end;
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;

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
        var v: IEnumerable<int> := new Gen<int>(5, true);
        total := total + v.Count();
      catch
        InvalidOperationException => t.Hit()
      end try;
    end for;
    Console.WriteLine(t.N.ToString());
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
