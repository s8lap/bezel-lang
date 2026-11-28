//! case: l5_9871
//! doc: stdlib
//! section: 5
//! title: Count, Last, ToArray and a repeated First().Length over Gen<string> read the element each time
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 28.9
//! expect: run
//! output: 3
//!   ab
//!   3
//!   200
//! notes: Harvested from the #9844 review (r43-rev-c261-9844, probe z5_linq_terms). The enumerator
//!   yields its element three times, so Count() is 3, Last() is "ab", ToArray().Count is 3. The
//!   loop then adds First().Length = 2 on each of 100 iterations: 200. Lines: 3, ab, 3, 200.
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
    using var d := new Gen<string>("ab");
    Console.WriteLine(d.Count());
    Console.WriteLine(d.Last());
    Console.WriteLine(d.ToArray().Count);
    var acc := 0;
    for var i in 0 ..< 100 do
      acc := acc + d.First().Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
