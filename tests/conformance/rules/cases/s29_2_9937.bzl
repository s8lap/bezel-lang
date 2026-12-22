//! case: s29_2_9937
//! doc: spec
//! section: 29.2
//! title: two instantiations of one generic source each iterate their own enumerator
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: 6
//!   6
//!   6
//!   6
//!   6
//!   6
//! notes: Harvested from the rv-10009 review (probe p01b).
module Conf;
public class EnA: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnA;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class EnT<T>: IEnumerator<int>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnT;
public class GSrc<T>: IEnumerable<int>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnT<T>(_tag);
  end GetEnumerator;
end GSrc;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    var b: GSrc<string> := new GSrc<string>("z");
    var n_b := 0;
    for var x in b do n_b := n_b + x; end for;
    Console.WriteLine(n_b);
    Console.WriteLine(b.Sum());
    Console.WriteLine(F(b));
    var a: GSrc<int> := new GSrc<int>(1);
    var n_a := 0;
    for var x in a do n_a := n_a + x; end for;
    Console.WriteLine(n_a);
    Console.WriteLine(a.Sum());
    Console.WriteLine(F(a));
  end Main;
end Program;
