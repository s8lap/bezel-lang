//! case: s28_3_9504
//! doc: spec
//! section: 28.3
//! title: an owned-field source viewed as IEnumerable survives a throwing GetEnumerator
//! rule: the holder is not responsible for disposal; the reference is valid only for as long as some other
//!   holder (the *source*) keeps the object alive
//! cites: 28.3.1, 28.5, 29.11
//! expect: run
//! output: 200
//!   200
//! notes: Harvested from the #9828 review (r43-rev-c269-9828, probe field_t2). Rewritten so the verdict does
//!   not depend on how many times an implementation calls GetEnumerator: the source is armed
//!   (GetEnumerator raises InvalidOperationException) inside Run after the view of the owned field _f is
//!   bound. Count() raises in all 200 iterations (t.N = 200) and adds nothing; the field's object is
//!   still owned and live, so k.Ping() adds 1 per iteration (200). Stdout-differing on base (SEGV).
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

public class Keeper
  private owned _f: TSource;
  public constructor() _f := new TSource(false); end constructor;
  public method Run(): int
    var v: IEnumerable<int> := _f;
    _f.Arm();
    return v.Count();
  end Run;
  public method Ping(): int
    return _f.Ping();
  end Ping;
end Keeper;

public class Program
  public static method Main(): int
    using var t := new Tally();
    var total := 0;
    for var i in 0 ..< 200 do
      using var k := new Keeper();
      try
        total := total + k.Run();
      catch
        InvalidOperationException => t.Hit()
      end try;
      total := total + k.Ping();
    end for;
    Console.WriteLine(t.N.ToString());
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
