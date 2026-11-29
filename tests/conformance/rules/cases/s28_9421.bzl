//! case: s28_9421
//! doc: spec
//! section: 28
//! title: a user IEnumerable<int> class passed through a lambda value is disposed exactly once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 28.3.11, 29.11, 27.7
//! expect: run
//! output: 3200
//!   800 800
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p02). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. Each pass calls f(new TSource()),
//!   g(new TSource()), f(q) and g(move q2), each returning 4: 16 per pass, 200 passes, 3200. Four
//!   sources are built per pass: 800 built, 800 disposed. Printing C and D together checks that
//!   every source built is disposed exactly once (a source that leaks leaves D below C). Green on
//!   staging (fix #9860).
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
    var f := lambda(v: IEnumerable<int>): int => v.Count();
    var g := lambda(owned v: IEnumerable<int>): int => v.Count();
    var total := 0;
    for var i in 0..<200 do
      total := total + f(new TSource());
      total := total + g(new TSource());
      using var q := new TSource();
      total := total + f(q);
      var q2 := new TSource();
      total := total + g(move q2);
    end for;
    Console.WriteLine(total);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
