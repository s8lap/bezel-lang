//! case: s28_9428
//! doc: spec
//! section: 28
//! title: borrowed and fresh source arguments built before a later argument throws are each disposed once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 22.5, 28.3.11, 29.11
//! expect: run
//! output: 400
//!   400 400
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p14). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. Boom(i) always throws after the
//!   source argument is evaluated. Two calls per pass are caught: 400. Two sources per pass, the
//!   named q and the fresh one: 400 built, 400 disposed. Printing C and D together checks that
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
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end;
    return i;
  end Boom;
  public static method Main()
    var f := lambda(v: IEnumerable<int>, k: int): int => v.Count() + k;
    var caught := 0;
    for var i in 0..<200 do
      using var q := new TSource();
      try
        _ := f(q, Boom(i));
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
      try
        _ := f(new TSource(), Boom(i));
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
