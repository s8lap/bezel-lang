//! case: l5_9994
//! doc: stdlib
//! section: 5
//! title: an operator over a user generic enumerable of generic enumerables keeps both instantiations
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 14.1, 29.11
//! expect: run
//! output: 400
//! notes: Harvested from the #9810 review (r43-rev-c254-9810, probe p2_nested). Gen<Gen<string>> over
//!   Gen<string>: the outer element is a class instance whose own First() must run at string. Gen
//!   yields its stored value twice (the enumerator stops at _i >= 2). outer.First() is the inner
//!   Gen<string>; g.First() is "in" (length 2); outer.Count() = 2; 4 per iteration, 100 iterations =
//!   400.
module Conf;

public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 2 then return false; end;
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
    for var i in 0..<100 do
      using var inner := new Gen<string>("in");
      using var outer := new Gen<Gen<string>>(inner);
      var g := outer.First();
      acc := acc + g.First().Length + outer.Count();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
