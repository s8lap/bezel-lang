//! case: s28_9422
//! doc: spec
//! section: 28
//! title: a user IEnumerable<int> class passed to a lambda value whose body throws is disposed exactly once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 28.3.11, 29.11, 27.7
//! expect: run
//! output: 800
//!   800 800
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p03). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. Every lambda body throws
//!   InvalidOperationException because Count() is 4, which is above 0. Four calls per pass are
//!   caught: 800. Four sources per pass are built: 800 built, 800 disposed. Printing C and D
//!   together checks that every source built is disposed exactly once (a source that leaks leaves
//!   D below C). Green on staging (fix #9860).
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
    var f := lambda(v: IEnumerable<int>): int => do
      if v.Count() > 0 then throw new InvalidOperationException("x"); end;
      return 0;
    end;
    var g := lambda(owned v: IEnumerable<int>): int => do
      if v.Count() > 0 then throw new InvalidOperationException("x"); end;
      return 0;
    end;
    var caught := 0;
    for var i in 0..<200 do
      try
        _ := f(new TSource());
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
      try
        _ := g(new TSource());
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
      using var q := new TSource();
      try
        _ := f(q);
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
      var q2 := new TSource();
      try
        _ := g(move q2);
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
