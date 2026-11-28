//! case: l4_12_9894
//! doc: stdlib
//! section: 4.12
//! title: a generic user enumerable at int: direct MoveNext and Current agree with First
//! rule: `IEnumerator<T>.Current` is non-destructive — it returns a borrow of the
//!   most-recently-yielded value
//! cites: 4.12, 5, 14.1
//! expect: run
//! output: True
//!   7
//!   7
//! notes: Harvested from the #9844 review (r43-rev-c261-9844, probe z2_int_direct).
//!   Gen<int>(7).GetEnumerator(): MoveNext() returns true on the first call (True), Current is
//!   the stored 7; First() starts a fresh enumerator and returns its first element, 7. Lines:
//!   True, 7, 7.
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
    using var d := new Gen<int>(7);
    using var e := d.GetEnumerator();
    Console.WriteLine(e.MoveNext());
    Console.WriteLine(e.Current);
    Console.WriteLine(d.First());
    return 0;
  end Main;
end Program;
