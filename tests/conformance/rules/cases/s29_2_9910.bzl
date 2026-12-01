//! case: s29_2_9910
//! doc: spec
//! section: 29.2
//! title: a for over a source whose enumerator class reads a T-typed Current of a generic ancestor
//!   at long
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 10000000000
//! issue: 9997
//! notes: The for loop calls GetEnumerator, then MoveNext and Current on the returned enumerator
//!   (29.2). Mid is a non-generic class whose base clause AbsG<long> fixes T := long (14.1), so its
//!   inherited non-virtual Current reads the stored long: two elements of 5000000000 sum to
//!   10000000000. Pinned by #9997, where the enumerator was never compiled to be driven.
module Conf;
// trace: Src.GetEnumerator returns a Mid holding 5000000000L; MoveNext is true twice (_i 1, 2), then false
// trace: Current is _t at T = long each time, so n = 5000000000 + 5000000000 = 10000000000

public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;

public class Mid: AbsG<long>
  public constructor(t: long) base(t); end constructor;
end Mid;

public class Src: IEnumerable<long>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<long>
    return new Mid(5000000000L);
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
