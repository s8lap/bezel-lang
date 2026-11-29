//! case: s28_9424
//! doc: spec
//! section: 28
//! title: a user IEnumerable<int> class passed through `?(...)` on a non-null function value is disposed once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 7.6, 28.3.11, 29.11
//! expect: run
//! output: 2400
//!   600 600
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p05). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. g and f are non-null, so g?(new
//!   TSource()), f?(new TSource()) and g?(move q) each return 4 (the fallback 0 is not used): 12
//!   per pass, 2400. Three sources per pass: 600 built, 600 disposed. Printing C and D together
//!   checks that every source built is disposed exactly once (a source that leaks leaves D below
//!   C). Green on staging (fix #9860).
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
  public static method Main()
    var g: ((owned IEnumerable<int>) -> int)? := lambda(owned v: IEnumerable<int>): int => v.Count();
    var f: ((IEnumerable<int>) -> int)? := lambda(v: IEnumerable<int>): int => v.Count();
    var total := 0;
    for var i in 0..<200 do
      total := total + (g?(new TSource()) ?? 0);
      total := total + (f?(new TSource()) ?? 0);
      var q := new TSource();
      total := total + (g?(move q) ?? 0);
    end for;
    Console.WriteLine(total);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
