//! case: s29_2_9934
//! doc: spec
//! section: 29.2
//! title: a generic subclass with its own parameter iterates the base enumerator at the base
//!   argument
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: 1000
//!   1000
//!   1000
//! notes: Harvested from the rv-10009 review (probe w).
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
  private _v: T;
  private _i: int := 0;
  private _k: int := 100;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i * _k;
end EnT;
public class GSrc<T>: IEnumerable<int>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnT<T>(_tag);
  end GetEnumerator;
end GSrc;
public class Mid<T>: GSrc<string>
  public constructor(k: T) base("s"); end constructor;
end Mid;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    var a: Mid<int> := new Mid<int>(1);
    var n_a := 0;
    for var x in a do n_a := n_a + x; end for;
    Console.WriteLine(n_a);
    Console.WriteLine(a.Sum());
    Console.WriteLine(F(a));
  end Main;
end Program;
