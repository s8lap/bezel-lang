//! case: l5_9870
//! doc: stdlib
//! section: 5
//! title: First() inside a generic method over Gen<T> returns the element at each instantiation
//! rule: LINQ-style extension methods on `IEnumerable<T>`.
//! cites: 5, 14.1, 28.9
//! expect: run
//! output: ab
//!   5
//! notes: Harvested from the #9844 review (r43-rev-c261-9844, probe z4_generic_method). Pick<T>(g)
//!   returns g.First(), the stored element: Pick<string> on Gen<string>("ab") is "ab",
//!   Pick<int> on Gen<int>(5) is 5. Lines: ab, 5.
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
  public static method Pick<T>(g: Gen<T>): T
    return g.First();
  end Pick;

  public static method Main(): int
    using var d := new Gen<string>("ab");
    Console.WriteLine(Pick<string>(d));
    using var e := new Gen<int>(5);
    Console.WriteLine(Pick<int>(e));
    return 0;
  end Main;
end Program;
