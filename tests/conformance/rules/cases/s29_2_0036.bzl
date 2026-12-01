//! case: s29_2_0036
//! doc: spec
//! section: 29.2
//! title: a for over a fresh generic source temporary and over a factory result iterates the source
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance), the desugaring is:
//! cites: 29.2, 14.1, 28.3
//! expect: run
//! stdout: 30
//! notes: Harvested from the #9935 review (rev-c10-9935, probe p10_fresh_source, with a 3-iteration loop;
//!   the fresh-source disposal is not observable from a corpus run row). The source is an owned temporary
//!   (`new Gen<string>(..)`) and a factory result (`Make`), both bound to `__source` by the desugaring.
//!   Trace. For i in 0..2: "t" + i is 2 characters, two elements, so 4; Make("uv") is "uv!", 3 characters,
//!   two elements, so 6. Each i adds 10: 30.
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
  private static method Make(s: string): owned Gen<string>
    return new Gen<string>(s + "!");
  end Make;

  public static method Main()
    var acc := 0;
    for var i in 0..<3 do
      for var x in new Gen<string>("t" + i.ToString()) do acc := acc + x.Length; end;
      for var x in Make("uv") do acc := acc + x.Length; end;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
