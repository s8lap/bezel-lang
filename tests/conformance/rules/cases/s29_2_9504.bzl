//! case: s29_2_9504
//! doc: spec
//! section: 29.2
//! title: a for over a class whose base swaps its type arguments binds the substituted element and sums it
//! rule: or implements `IEnumerable<T>` through inheritance
//! cites: 29.2, 14.1
//! expect: run
//! stdout: 15
//! notes: Harvested from the #9899 review (r43-rev-c297-9899, probe r1_cross_reject, accepting twin). At
//!   GCross<string, int> the element is int (U); EnV<int> yields 5 three times, so the sum is 15.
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
    var t := 0;
    for var v in cr do
      var n: int := v;
      t := t + n;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
