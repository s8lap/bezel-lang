//! case: s29_2_9503
//! doc: spec
//! section: 29.2
//! title: the element of a for over a class whose base swaps its type arguments is the substituted argument
//! rule: or implements `IEnumerable<T>` through inheritance
//! cites: 29.2, 14.1
//! expect: reject
//! diagnostic: implicitly convertible
//! notes: Harvested from the #9899 review (r43-rev-c297-9899, probe r1_cross_reject, instantiated the other
//!   way round so the element is int). GCross<T, U> extends GBase2<U, T>, which implements
//!   IEnumerable<first argument>; at GCross<string, int> the first argument is U = int, so the element is
//!   int and binding it to a string is a type mismatch. Accepting twin: s29_2_9504.
module Conf;

public class EnI: IEnumerator<int>
  private _i: int := 0;
  public constructor()
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnI;
public class EnV<V>: IEnumerator<V>
  private _i: int := 0;
  private _v: V;
  public constructor(v: V)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: V => _v;
end EnV;
public class GBase2<T, U>: IEnumerable<T>
  private _v: T;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new EnV<T>(_v);
  end GetEnumerator;
end GBase2;
public class GCross<T, U>: GBase2<U, T>
  public constructor(v: U)
    base(v);
  end constructor;
end GCross;

public class Program
  public static method Main()
    using var cr: GCross<string, int> := new GCross<string, int>(5);
    for var v in cr do
      var n: string := v;
    end for;
  end Main;
end Program;
