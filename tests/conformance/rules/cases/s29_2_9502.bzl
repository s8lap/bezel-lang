//! case: s29_2_9502
//! doc: spec
//! section: 29.2
//! title: a for over a class implementing IEnumerable<int> through an interface binds an int and sums it
//! rule: or implements `IEnumerable<T>` through inheritance
//! cites: 29.2, 14.1
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9899 review (r43-rev-c297-9899, probe r3_iface_chain_reject, accepting twin).
//!   EnI yields 1, 2, 3 (MoveNext increments _i before Current reads it, stops after 3): the sum is 6.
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
    var t := 0;
    for var v in ii do
      var n: int := v;
      t := t + n;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
