//! case: s29_2_9926
//! doc: spec
//! section: 29.2
//! title: inherited protected-field reads in the middle and the leaf compose with a for-in over the enumerator
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 20000000021
//! issue: 10042
//! notes: Harvested from the rev-m41 (#10042) review (probe p5b_U_spelling, re-spelled with the property
//!   Current; written fresh from 29.2 and 14.1)
module Conf;
// trace: for-in: n = 2 * (5000000000 + 7) = 10000000014. l is a fresh Leaf: Sum() = _t.A + _t.B = 5000000007, Peek().A = 5000000000. Total 10000000014 + 5000000007 + 5000000000 = 20000000021.

public record Pair<V>(A: V, B: V);
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T)
    _t := t;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;

public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>)
    base(t);
  end constructor;
  public method Peek(): Pair<U> => _t;
end Mid;

public class Leaf: Mid<long>
  public constructor(t: Pair<long>)
    base(t);
  end constructor;
  public method Sum(): long => _t.A + _t.B;
end Leaf;

public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x.A + x.B;
    end for;
    using var l := new Leaf(new Pair<long>(5000000000L, 7L));
    n := n + l.Sum() + l.Peek().A;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
