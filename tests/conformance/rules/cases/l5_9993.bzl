//! case: l5_9993
//! doc: stdlib
//! section: 5
//! title: a stdlib operator over six instantiations of one user generic enumerable yields each element type
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 14.1, 29.11
//! expect: run
//! output: 7800
//!   xyz
//!   41
//!   41
//! notes: Harvested from the #9810 review (r43-rev-c254-9810, probe p1_multi_inst). Gen<string>, Gen<int>,
//!   Gen<double>, Gen<bool> and Gen<long> are live in one program, so each receiver must drive its
//!   own instantiation. Each Gen<T> yields its stored value three times. Per iteration:
//!   a.First().Length 2 + b.First() 7 + a.Count() 3 + b.Count() 3 = 15; b.Last() 7 + a.Last().Length
//!   2 = 9; d.First() > 1.0, e.First() and f.Last() > 8 add 3; the four ToArray().Count add 3 each =
//!   12; 39 per iteration, 200 iterations = 7800. Then First() of Gen<string>("xyz") is xyz, First()
//!   of Gen<int>(41) is 41 and Max() of Gen<int>(41) is 41.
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

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var a := new Gen<string>("ab");
      using var b := new Gen<int>(7);
      using var d := new Gen<double>(1.5);
      using var e := new Gen<bool>(true);
      using var f := new Gen<long>(9);
      acc := acc + a.First().Length + b.First() + a.Count() + b.Count();
      acc := acc + b.Last() + a.Last().Length;
      if d.First() > 1.0 then acc := acc + 1; end;
      if e.First() then acc := acc + 1; end;
      if f.Last() > 8 then acc := acc + 1; end;
      acc := acc + a.ToArray().Count + b.ToArray().Count + d.ToArray().Count + e.ToArray().Count;
    end for;
    Console.WriteLine(acc);
    using var a2 := new Gen<string>("xyz");
    using var b2 := new Gen<int>(41);
    Console.WriteLine(a2.First());
    Console.WriteLine(b2.First());
    Console.WriteLine(b2.Max());
    return 0;
  end Main;
end Program;
