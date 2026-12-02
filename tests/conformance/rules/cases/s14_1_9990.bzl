//! case: s14_1_9990
//! doc: spec
//! section: 14.1
//! title: a three-level generic ancestor chain carries a nullable type argument through every substitution
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 7.1, 7.7
//! expect: run
//! stdout: 18
//! issue: 10051
//! notes: Harvested from rev-m85 (#10051) probes; the reviewer's sentences were paraphrased, so the rule: is taken verbatim from the spec.
module Conf;
// trace: Leaf: Mid2<long> gives Mid<long> gives AbsG<long?>, so Leaf is an IEnumerator<long?>; MoveNext is true twice, Current is 9 each time, `x ?? 0L` is 9; n = 18 on each of the three rounds.
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public method Current(): T => _t;
end AbsG;
public abstract class Mid<U>: AbsG<U?>
  public constructor(t: U?) base(t); end constructor;
end Mid;
public abstract class Mid2<V>: Mid<V>
  public constructor(t: V?) base(t); end constructor;
end Mid2;
public class Leaf: Mid2<long>
  public constructor(t: long?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long?>
  public virtual method GetEnumerator(): owned IEnumerator<long?>
    return new Leaf(9L);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    for var r in 0..<3 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + (x ?? 0L); end for;
      Console.WriteLine(n.ToString());
    end for;
  end Main;
end Program;
