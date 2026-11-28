//! case: s28_4_0009
//! doc: spec
//! section: 28.4
//! title: destructors of a user generic enumerable and its base each run once after operator calls
//! rule: Its body runs exactly once, the first time `Dispose()` is called.
//! cites: 28.4, 28.9, 29.11
//! expect: run
//! output: 21
//!   1
//!   1
//!   1
//!   0
//! notes: Harvested from the #9810 review (r43-rev-c254-9810, probe p10_once). Counters replace the
//!   probe's destructor prints so the number of enumerators an operator creates is not asserted. StrD
//!   derives from Base<string> and both declare destructors. a = StrD("zz0"), g = Gen<string>("gg0"),
//!   each yields its string three times: a.First().Length 3 + a.Count() 3 + a.ToArray().Count 3 +
//!   g.Last().Length 3 + g.Count() 3 = 15; a.Min().Length 3 + g.Max().Length 3 = 6; acc 21. At the
//!   end of the do block each using var disposes once: Base<string>'s destructor 1, StrD's 1, Gen's
//!   1. Every enumerator the operators created was disposed, so created minus destroyed is 0.
module Conf;

public class Tally
  public static enumsMade: int := 0;
  public static enumsGone: int := 0;
  public static baseGone: int := 0;
  public static strdGone: int := 0;
  public static genGone: int := 0;
end Tally;

public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T)
    _v := v;
    Tally.enumsMade := Tally.enumsMade + 1;
  end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
  destructor
    Tally.enumsGone := Tally.enumsGone + 1;
  end destructor;
end GEn;

public class Base<T>: IEnumerable<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public virtual method Extra(): int return 1; end Extra;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
  destructor
    Tally.baseGone := Tally.baseGone + 1;
  end destructor;
end Base;

public class StrD: Base<string>
  public constructor(v: string) base(v); end constructor;
  public override method Extra(): int return 2; end Extra;
  destructor
    Tally.strdGone := Tally.strdGone + 1;
  end destructor;
end StrD;

public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
  destructor
    Tally.genGone := Tally.genGone + 1;
  end destructor;
end Gen;

public class Program
  public static method Main(): int
    var acc := 0;
    do
      using var a := new StrD("zz0");
      using var g := new Gen<string>("gg0");
      acc := acc + a.First().Length + a.Count() + a.ToArray().Count + g.Last().Length + g.Count();
      acc := acc + a.Min().Length + g.Max().Length;
    end do;
    Console.WriteLine(acc);
    Console.WriteLine(Tally.baseGone);
    Console.WriteLine(Tally.strdGone);
    Console.WriteLine(Tally.genGone);
    Console.WriteLine(Tally.enumsMade - Tally.enumsGone);
    return 0;
  end Main;
end Program;
