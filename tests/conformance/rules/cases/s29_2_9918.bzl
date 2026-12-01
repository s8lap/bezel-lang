//! case: s29_2_9918
//! doc: spec
//! section: 29.2
//! title: a for over a source returning an enumerator class or its subclass drives each as itself
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 6
//!   6
//!   9
//! issue: 9995
//! notes: Harvested from the #9995 review (rev-m27, probe p6_subclass_in_set; written fresh from 29.2). A
//!   source returns EnA<T>, its subclass EnA2<T> (which inherits MoveNext and Current), or the unrelated
//!   EnB<T>, by k; the loop drives each returned object.
module Conf;
// trace: SubSet<int>(3, k): k = 0 EnA: two items, 6. k = 1 EnA2 inherits EnA: two items, 6. k = 2 EnB: three
// trace: items, 9

public class EnA<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnA;

public class EnB<T>: IEnumerator<T>
  private _pad: long := 0L;
  private _v: T;
  private _j: int := 0;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _j := _j + 1;
    return _j <= 3;
  end MoveNext;
  public property Current: T => _v;
end EnB;

public class EnA2<T>: EnA<T>
  public constructor(v: T)
    base(v);
  end constructor;
end EnA2;

public class SubSet<T>: IEnumerable<T>
  private _v: T;
  private _k: int;
  public constructor(v: T, k: int)
    _v := v;
    _k := k;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _k = 0 then return new EnA<T>(_v); end if;
    if _k = 1 then return new EnA2<T>(_v); end if;
    return new EnB<T>(_v);
  end GetEnumerator;
end SubSet;

public class Program
  public static method Main()
    for var k in 0 ..< 3 do
      using var m := new SubSet<int>(3, k);
      var s := 0;
      for var x in m do
        s := s + x;
      end for;
      Console.WriteLine(s.ToString());
    end for;
  end Main;
end Program;
