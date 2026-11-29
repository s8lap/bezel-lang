//! case: s28_9425
//! doc: spec
//! section: 28
//! title: a user IEnumerable<int> class passed through a recursive method reference is disposed exactly once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 29.11, 27.6, 27.7
//! expect: run
//! output: 2600
//!   400 400
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p07). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. Rec(v, 0) returns v.Count(), 4, and
//!   Rec(v, k) returns Rec(v, k - 1) + 1, so Rec(v, 3) is 7 and Rec(v, 2) is 6. Each pass adds 7
//!   + 6 = 13: 2600. Two sources per pass: 400 built, 400 disposed. Printing C and D together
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
  public static method Rec(v: IEnumerable<int>, k: int): int
    if k = 0 then return v.Count(); end;
    var f: (IEnumerable<int>, int) -> int := Rec;
    return f(v, k - 1) + 1;
  end Rec;
  public static method Main()
    var f: (IEnumerable<int>, int) -> int := Rec;
    var total := 0;
    for var i in 0..<200 do
      total := total + f(new TSource(), 3);
      using var q := new TSource();
      total := total + f(q, 2);
    end for;
    Console.WriteLine(total);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
