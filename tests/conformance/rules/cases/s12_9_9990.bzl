//! case: s12_9_9990
//! doc: spec
//! section: 12.9
//! title: an IEnumerator<long?> ancestor is not an IEnumerator<long> (no variance over value types)
//! rule: Variance applies only when the type argument is a reference type.
//! cites: 12.9, 5.1, 14.1
//! expect: reject
//! diagnostic: IEnumerator
//! issue: 10051
//! notes: Harvested from rev-m85 (#10051) probes; the reviewer's sentences were paraphrased, so the rule: is taken verbatim from the spec.
module Conf;
// trace: Leaf is an IEnumerator<long?> (AbsG<U?> at U := long); returning it as IEnumerator<long> would need a variant conversion at a value-typed argument, which variance excludes; `return new Leaf(5L)` is the single error. Twin: s7_7_9990 (the IEnumerator<long?> spelling).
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
public class Leaf: Mid<long>
  public constructor(t: long?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long>
  public virtual method GetEnumerator(): owned IEnumerator<long>
    return new Leaf(5L);
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    for var r in 0..<3 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x; end for;
      Console.WriteLine(n.ToString());
    end for;
  end Main;
end Program;
