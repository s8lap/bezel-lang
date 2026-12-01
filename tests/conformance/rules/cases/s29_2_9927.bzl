//! case: s29_2_9927
//! doc: spec
//! section: 29.2
//! title: a middle class crossing the ancestor's two parameters still runs the ancestor at its own binding
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 10000000014
//! issue: 10058
//! notes: Harvested from the rev-c28 (#10058) review (probe e1_swapped_params, re-spelled with the
//!   property Current; written fresh from 29.2 and 14.1)
module Conf;
// trace: AbsG<T, U>: IEnumerator<Pair<T>>. Mid<U, T>: AbsG<U, Pair<T>> binds the ancestor's T to the middle's U and the ancestor's U to Pair<T>. Leaf: Mid<long, string> gives ancestor T = long, so Current is a Pair<long>.
// trace: n = 2 * (5000000000 + 7) = 10000000014.

public record Pair<V>(A: V, B: V);

public abstract class AbsG<T, U>: IEnumerator<Pair<T>>
  protected _t: Pair<T>;
  protected _u: U;
  protected _i: int := 0;
  public constructor(t: Pair<T>, u: U)
    _t := t;
    _u := u;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: Pair<T> => _t;
end AbsG;

public abstract class Mid<U, T>: AbsG<U, Pair<T>>
  public constructor(t: Pair<U>, u: Pair<T>)
    base(t, u);
  end constructor;
end Mid;

public class Leaf: Mid<long, string>
  public constructor(t: Pair<long>, u: Pair<string>)
    base(t, u);
  end constructor;
end Leaf;

public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L), new Pair<string>("a", "b"));
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x.A + x.B;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
