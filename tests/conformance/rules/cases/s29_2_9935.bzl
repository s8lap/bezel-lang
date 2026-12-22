//! case: s29_2_9935
//! doc: spec
//! section: 29.2
//! title: a generic method iterates a generic source at its own type parameter
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: 1000
//! notes: Harvested from the rv-10009 review (probe m4).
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
public class H
  public static method D<U>(s: GSrc<U>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n + s.Sum();
  end D;
end H;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    var a: GSrc<int> := new GSrc<int>(1);
    Console.WriteLine(H.D<int>(a) / 2);
  end Main;
end Program;
