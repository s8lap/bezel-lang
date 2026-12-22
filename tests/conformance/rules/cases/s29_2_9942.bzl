//! case: s29_2_9942
//! doc: spec
//! section: 29.2
//! title: a virtual GetEnumerator returning the parameter type drives a string instantiation
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: abab
//!   abab
//! issue: 10899
//! notes: Harvested from the rv-10009 review.
module Conf;
public class EnV<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnV;
public class GS<T>: IEnumerable<T>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<T>
    return new EnV<T>(_tag);
  end GetEnumerator;
end GS;
public class GF
  public static method S(s: IEnumerable<string>)
    for var x in s do Console.Write(x); end for;
    Console.WriteLine();
  end S;
end GF;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    var a: GS<string> := new GS<string>("ab");
    for var x in a do Console.Write(x); end for;
    Console.WriteLine();
    GF.S(a);
  end Main;
end Program;
