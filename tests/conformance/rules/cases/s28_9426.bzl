//! case: s28_9426
//! doc: spec
//! section: 28
//! title: several IEnumerable<int> formals of one lambda, one source passed twice, each source disposed once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 28.3.11, 29.11, 27.7
//! expect: run
//! output: 12800 1400 1400
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p23). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. f(a, b) is a.Count() + b.Sum() = 4
//!   + 10 = 14. g(a, b, c) is 4 + 4 + 10 = 18. Per pass: f(q, q) = 14, f(new, q) = 14, g(new, q,
//!   new) = 18, g(move r, new, new) = 18, which is 64; 200 passes give 12800. Sources per pass:
//!   q, 1, 2, r, 2, which is 7: 1400 built, 1400 disposed. Printing C and D together checks that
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
    var f := lambda(a: IEnumerable<int>, b: IEnumerable<int>): int => a.Count() + b.Sum();
    var g := lambda(owned a: IEnumerable<int>, b: IEnumerable<int>, owned c: IEnumerable<int>): int => a.Count() + b.Count() + c.Sum();
    var t := 0;
    for var i in 0..<200 do
      using var q := new TSource();
      t := t + f(q, q);
      t := t + f(new TSource(), q);
      t := t + g(new TSource(), q, new TSource());
      var r := new TSource();
      t := t + g(move r, new TSource(), new TSource());
    end for;
    Console.WriteLine($"{t} {Cnt.C} {Cnt.D}");
  end Main;
end Program;
