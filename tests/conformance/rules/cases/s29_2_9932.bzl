//! case: s29_2_9932
//! doc: spec
//! section: 29.2
//! title: for over a non-generic subclass of a generic source uses the inherited enumerator
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: 1000
//! notes: Harvested from the rv-10009 review (probe m1).
module Conf;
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
public class Mid: GSrc<string>
  public constructor() base("ss"); end constructor;
end Mid;
public class Program
  public static method Main()
    var a: Mid := new Mid();
    var n_a := 0;
    for var x in a do n_a := n_a + x; end for;
    Console.WriteLine(n_a);
  end Main;
end Program;
