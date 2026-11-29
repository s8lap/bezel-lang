//! case: s7_6_9421
//! doc: spec
//! section: 7.6
//! title: a null function value invoked with `?(...)` evaluates none of its arguments
//! rule: when it is null the invocation does not occur and the argument expressions are not evaluated
//! cites: 7.6, 28.3.11
//! expect: run
//! output: 800
//!   200 200
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p04). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. f and g are null, so every f?(...)
//!   and g?(...) yields the fallback 1 and builds no argument: four fallbacks per pass, 800. Only
//!   the local q is built, once per pass: 200 built, 200 disposed. A compiler that evaluated the
//!   arguments would build 800. Printing C and D together checks that every source built is
//!   disposed exactly once (a source that leaks leaves D below C). Green on staging (fix #9860).
module Conf;
public class Cnt
  public static D: int := 0;
  public static C: int := 0;
end Cnt;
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
  public constructor() Cnt.C := Cnt.C + 1; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
  destructor
    Cnt.D := Cnt.D + 1;
  end destructor;
end TSource;
public class Program
  public static method Make(): owned TSource
    return new TSource();
  end Make;
  public static method Main()
    var f: ((IEnumerable<int>) -> int)? := null;
    var g: ((owned IEnumerable<int>) -> int)? := null;
    var total := 0;
    for var i in 0..<200 do
      total := total + (f?(new TSource()) ?? 1);
      total := total + (g?(new TSource()) ?? 1);
      total := total + (f?(Make()) ?? 1);
      using var q := new TSource();
      total := total + (f?(q) ?? 1);
    end for;
    Console.WriteLine(total);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
