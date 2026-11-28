//! case: l4_12_9893
//! doc: stdlib
//! section: 4.12
//! title: a non-generic IEnumerable<string> over a generic enumerator: First and direct Current agree
//! rule: `IEnumerator<T>.Current` is non-destructive — it returns a borrow of the
//!   most-recently-yielded value
//! cites: 4.12, 5, 14.1
//! expect: run
//! output: qq
//!   True
//!   qq
//! notes: Harvested from the #9844 review (r43-rev-c261-9844, probe z1_nongen_src).
//!   Foo.GetEnumerator returns GEn<string>("qq"). First() is the first element, "qq". The
//!   direct enumerator: MoveNext() with _i = 0 < 3 sets _i = 1 and returns true (rendered True,
//!   8.5); Current is the stored "qq". Lines: qq, True, qq.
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

public class Foo: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string>
    return new GEn<string>("qq");
  end GetEnumerator;
end Foo;

public class Program
  public static method Main(): int
    using var d := new Foo();
    Console.WriteLine(d.First());
    using var e := d.GetEnumerator();
    Console.WriteLine(e.MoveNext());
    Console.WriteLine(e.Current);
    return 0;
  end Main;
end Program;
