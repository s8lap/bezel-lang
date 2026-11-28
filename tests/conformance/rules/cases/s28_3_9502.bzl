//! case: s28_3_9502
//! doc: spec
//! section: 28.3
//! title: a named source viewed as IEnumerable survives a throwing GetEnumerator and stays usable
//! rule: the holder is not responsible for disposal; the reference is valid only for as long as some other
//!   holder (the *source*) keeps the object alive
//! cites: 28.3.1, 28.3.3, 29.11
//! expect: run
//! output: 200
//!   200
//! notes: Harvested from the #9828 review (r43-rev-c269-9828, probe named_t2). Rewritten so the verdict does
//!   not depend on how many times an implementation calls GetEnumerator: the source is armed
//!   (GetEnumerator raises InvalidOperationException) after the view v is bound and before Count() runs.
//!   Count() raises in all 200 iterations (t.N = 200) and adds nothing to total; the named source s is a
//!   borrowed holder's source, still live and usable afterwards, so s.Ping() adds 1 per iteration (200).
//!   Stdout-differing on base (the wrapper disposed the named source: SEGV).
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
      using var s := new TSource(false);
      try
        var v: IEnumerable<int> := s;
        s.Arm();
        total := total + v.Count();
      catch
        InvalidOperationException => t.Hit()
      end try;
      total := total + s.Ping();
    end for;
    Console.WriteLine(t.N.ToString());
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
