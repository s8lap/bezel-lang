//! case: s29_2_9931
//! doc: spec
//! section: 29.2
//! title: one middle class instantiated at long and at string gives two leaves, each read at its own binding
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 10000000024
//! issue: 10058
//! notes: Harvested from the rev-c28 (#10058) review (probe e8_two_instantiations, re-spelled with the
//!   property Current; written fresh from 29.2 and 14.1)
module Conf;
// trace: Mid<T>: AbsG<Pair<T>>. Leaf: Mid<long> over Pair(5000000000, 7) adds 2 * 5000000007 = 10000000014. LeafS: Mid<string> over Pair("aa", "bbb") adds 2 * (2 + 3) = 10. Total 10000000024.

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

public abstract class Mid<T>: AbsG<Pair<T>>
  public constructor(t: Pair<T>)
    base(t);
  end constructor;
end Mid;

public class Leaf: Mid<long>
  public constructor(t: Pair<long>)
    base(t);
  end constructor;
end Leaf;

public class LeafS: Mid<string>
  public constructor(t: Pair<string>)
    base(t);
  end constructor;
end LeafS;

public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;

public class SrcS: IEnumerable<Pair<string>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<string>>
    return new LeafS(new Pair<string>("aa", "bbb"));
  end GetEnumerator;
end SrcS;

public class Program
  public static method Main()
    using var d := new Src();
    using var e := new SrcS();
    var n: long := 0;
    for var x in d do
      n := n + x.A + x.B;
    end for;
    for var y in e do
      n := n + y.A.Length + y.B.Length;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
