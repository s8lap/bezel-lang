//! case: s7_10_9990
//! doc: spec
//! section: 7.10
//! title: a nullable type argument substituted into U? denotes U? itself, not a two-level optional
//! rule: When an unconstrained `T` is instantiated with a nullable type `U?`, the substituted `T?` denotes `U?` itself
//! cites: 7.10, 14.1
//! expect: run
//! stdout: 14
//! issue: 10051
//! notes: Harvested from rev-m85 (#10051) probes; the reviewer's sentences were paraphrased, so the rule: is taken verbatim from the spec.
module Conf;
// trace: Mid<long?> has AbsG<U?> with U := long?; U? denotes long? itself, so Leaf is an IEnumerator<long?> (as Src returns); Current is 7 twice, n = 14.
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
public class Leaf: Mid<long?>
  public constructor(t: long?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<long?>
  public virtual method GetEnumerator(): owned IEnumerator<long?>
    return new Leaf(7L);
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
