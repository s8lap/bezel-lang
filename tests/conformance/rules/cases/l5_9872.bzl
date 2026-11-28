//! case: l5_9872
//! doc: stdlib
//! section: 5
//! title: First, Count and Last over Gen<string> and Gen<int> in one program read each instantiation's element
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 14.1, 28.9
//! expect: run
//! output: ab
//!   3
//!   3
//! notes: Harvested from the #9844 review (r43-rev-c261-9844, probe p4_method_current). a =
//!   Gen<string>("ab"): First() is "ab", Count() is 3 (three MoveNext() calls return true). b =
//!   Gen<int>(3): Last() is 3. Lines: ab, 3, 3.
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
    using var a := new Gen<string>("ab");
    using var b := new Gen<int>(3);
    Console.WriteLine(a.First());
    Console.WriteLine(a.Count());
    Console.WriteLine(b.Last());
    return 0;
  end Main;
end Program;
