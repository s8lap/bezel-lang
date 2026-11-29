//! case: s28_9427
//! doc: spec
//! section: 28
//! title: an owned source argument built before a later argument throws is disposed exactly once
//! rule: Class instances are heap-allocated by `new` and must be disposed exactly once
//! cites: 22.5, 28.3.11, 29.11
//! expect: run
//! output: 600
//!   600 600
//! notes: Harvested from the #9860 review (r43-rev-c285-9860, probe p13). TSource is a user
//!   IEnumerable<int> class that counts its constructions (C) and destructions (D); its
//!   enumerator yields 1..4, so Count() is 4 and Sum() is 10. Boom(i) always throws, and the
//!   source argument precedes it in call-site textual order (22.5: supplied arguments are
//!   evaluated left to right), so each source is built before the throw. Three calls per pass are
//!   caught: 600. Three sources per pass: 600 built, 600 disposed. The callee never runs, so
//!   nothing but the unwind can dispose the already-built argument. Printing C and D together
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
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end;
    return i;
  end Boom;
  public static method Read(owned v: IEnumerable<int>, k: int): int
    return v.Count() + k;
  end Read;
  public static method Main()
    var f := lambda(owned v: IEnumerable<int>, k: int): int => v.Count() + k;
    var m: (owned IEnumerable<int>, int) -> int := Read;
    var caught := 0;
    for var i in 0..<200 do
      var q := new TSource();
      try
        _ := f(move q, Boom(i));
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
      var q2 := new TSource();
      try
        _ := m(move q2, Boom(i));
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
      try
        _ := m(new TSource(), Boom(i));
      catch
        InvalidOperationException => do caught := caught + 1; end
      end try;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine($"{Cnt.C} {Cnt.D}");
  end Main;
end Program;
