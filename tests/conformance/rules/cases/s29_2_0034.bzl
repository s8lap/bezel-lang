//! case: s29_2_0034
//! doc: spec
//! section: 29.2
//! title: a for over a user generic IEnumerable class runs at its string, int and double instantiations
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance), the desugaring is:
//! cites: 29.2, 14.1
//! expect: run
//! output: abcabc
//!   6
//!   2
//! notes: Harvested from the #9935 review (rev-c10-9935, probe p01_elems, without the Node and nested-Gen
//!   shapes and the 200x loop). The generic enumerator yields its stored value twice (MoveNext allows two
//!   steps). 14.1: a generic class's members run at its instantiation, so the loop reads Current at
//!   Gen<string>, Gen<int> and Gen<double> respectively. Trace. Gen<string>("abc"): "abc" twice,
//!   concatenated "abcabc". Gen<int>(3): 3 + 3 = 6. Gen<double>(1.5): x = 1.5 holds on both elements, so 2.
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
  public static method Main()
    using var s := new Gen<string>("abc");
    var line := "";
    for var x in s do line := line + x; end;
    Console.WriteLine(line);
    using var k := new Gen<int>(3);
    var sum := 0;
    for var x in k do sum := sum + x; end;
    Console.WriteLine(sum);
    using var d := new Gen<double>(1.5);
    var hits := 0;
    for var x in d do
      if x = 1.5 then hits := hits + 1; end;
    end;
    Console.WriteLine(hits);
  end Main;
end Program;
