//! case: s29_2_0035
//! doc: spec
//! section: 29.2
//! title: a user generic source passed as IEnumerable<T> to generic and non-generic methods iterates
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance), the desugaring is:
//! cites: 29.2, 14.1, 29.11
//! expect: run
//! output: 4
//!   abab
//! notes: Harvested from the #9838/#9935 review (rev-c10-9935, probe p04_generic_method, without the Gen<V>
//!   method and the 200x loop). Passing a Gen<string> or Gen<int> where an IEnumerable<T> is expected
//!   wraps the user class at its instantiation, and the callee's `for` desugars over IEnumerable<T>.
//!   Trace. CountAll<string>(Gen<string>("ab")) counts 2 elements and CountAll<int>(Gen<int>(9)) counts 2,
//!   so 4. Join(Gen<string>("ab")) concatenates "ab" twice: "abab".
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
  private static method CountAll<T>(xs: IEnumerable<T>): int
    var n := 0;
    for var x in xs do n := n + 1; end;
    return n;
  end CountAll;

  private static method Join(xs: IEnumerable<string>): string
    var s := "";
    for var x in xs do s := s + x; end;
    return s;
  end Join;

  public static method Main()
    using var s := new Gen<string>("ab");
    using var k := new Gen<int>(9);
    Console.WriteLine(CountAll<string>(s) + CountAll<int>(k));
    Console.WriteLine(Join(s));
  end Main;
end Program;
