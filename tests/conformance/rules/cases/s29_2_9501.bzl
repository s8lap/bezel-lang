//! case: s29_2_9501
//! doc: spec
//! section: 29.2
//! title: the element of a for over a class implementing IEnumerable<int> through an interface is int
//! rule: or implements `IEnumerable<T>` through inheritance
//! cites: 29.2, 14.1, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! notes: Harvested from the #9899 review (r43-rev-c297-9899, probe r3_iface_chain_reject). ImplInts<string>
//!   implements IInts, which extends IEnumerable<int>, so the element read by the for variable is int;
//!   binding it to a string is a type mismatch. Accepting twin: s29_2_9502.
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
public interface IInts: IEnumerable<int>
end IInts;
public class ImplInts<T>: IInts
  public constructor()
  end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnI();
  end GetEnumerator;
end ImplInts;

public class Program
  public static method Main()
    using var ii: ImplInts<string> := new ImplInts<string>();
    for var v in ii do
      var n: string := v;
    end for;
  end Main;
end Program;
