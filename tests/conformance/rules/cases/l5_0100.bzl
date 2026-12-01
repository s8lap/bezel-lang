//! case: l5_0100
//! doc: stdlib
//! section: 5
//! title: stdlib operators over a user generic IEnumerable class run at its instantiation
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 14.1, 29.2
//! expect: run
//! stdout: 2 2 0 xyz 6 4
//! notes: Harvested from the #9838 review (rev-c10-9935, probe p05_linq, one pass and without ToArray). The
//!   source Gen<string>("xyz") yields "xyz" twice. Trace. Count() = 2. Where(Length > 2).Count() = 2 (both
//!   are 3 characters). Where(Length > 5).Count() = 0. First() = "xyz". Select(Length) yields 3, 3 and the
//!   loop sums them: 6. Concat with Gen<string>("q") (two elements) has 2 + 2 = 4 elements.
module Conf;

public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 2 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;

public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;

public class Program
  public static method Main()
    using var s := new Gen<string>("xyz");
    using var t := new Gen<string>("q");
    var sum := 0;
    for var n in s.Select(lambda(x) => x.Length) do sum := sum + n; end;
    Console.WriteLine($"{s.Count()} {s.Where(lambda(x) => x.Length > 2).Count()} {s.Where(lambda(x) => x.Length > 5).Count()} {s.First()} {sum} {s.Concat(t).Count()}");
  end Main;
end Program;
