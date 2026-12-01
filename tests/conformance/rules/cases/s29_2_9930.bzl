//! case: s29_2_9930
//! doc: spec
//! section: 29.2
//! title: a middle class spelling its parameter T as the ancestor's reads string elements at the leaf
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance),
//!   the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 10
//! issue: 10058
//! notes: Harvested from the rev-c28 (#10058) review (probe e7_class_elem, re-spelled with the property
//!   Current; written fresh from 29.2 and 14.1 (reference-typed elements))
module Conf;
// trace: Leaf: Mid<string>, Mid<T>: Mid0<T>, Mid0<T>: AbsG<Pair<T>>: the element is Pair<string>("aa", "bbb"). Length sum per element is 2 + 3 = 5; yielded twice: 10.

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

public abstract class Mid0<T>: AbsG<Pair<T>>
  public constructor(t: Pair<T>)
    base(t);
  end constructor;
end Mid0;

public abstract class Mid<T>: Mid0<T>
  public constructor(t: Pair<T>)
    base(t);
  end constructor;
end Mid;

public class Leaf: Mid<string>
  public constructor(t: Pair<string>)
    base(t);
  end constructor;
end Leaf;

public class Src: IEnumerable<Pair<string>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<string>>
    return new Leaf(new Pair<string>("aa", "bbb"));
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x.A.Length + x.B.Length;
    end for;
    Console.WriteLine(n.ToString());
  end Main;
end Program;
