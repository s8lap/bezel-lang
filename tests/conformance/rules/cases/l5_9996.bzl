//! case: l5_9996
//! doc: stdlib
//! section: 5
//! title: Last() over Gen<string> stored into a field reads the element after the source is gone
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 28.9, 29.11
//! expect: run
//! output: 1390
//! notes: Harvested from the #9810 review (r43-rev-c254-9810, probe p6b). A string element passes through
//!   an operator over a user generic enumerable; every run must read the element it was given. Each
//!   of the 300 iterations builds Gen<string>("s" + i + "x"), whose element has length digits(i) + 2;
//!   the digit counts total 10*1 + 90*2 + 200*3 = 790 over i = 0..299, so the lengths total 790 + 600
//!   = 1390. Last() once, read through the Holder field: 1390.
module Conf;

public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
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

public class Holder
  public S: string := "";
  public constructor() end constructor;
end Holder;

public class Program
  public static method Mk(i: int): string
    return "s" + i.ToString();
  end Mk;

  public static method Ret(g: Gen<string>): string
    return g.ElementAt(1);
  end Ret;

  public static method Main(): int
    var acc := 0;
    using var h := new Holder();
    for var i in 0..<300 do
      using var g := new Gen<string>(Mk(i) + "x");
      h.S := g.Last(); acc := acc + h.S.Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
