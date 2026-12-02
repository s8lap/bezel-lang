//! case: s7_7_9990
//! doc: spec
//! section: 7.7
//! title: a null element read through a generic ancestor coalesces to the right operand
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 14.1
//! expect: run
//! stdout: 0
//! issue: 10051
//! notes: Harvested from rev-m85 (#10051) probes; the reviewer's sentences were paraphrased, so the rule: is taken verbatim from the spec.
module Conf;
// trace: Leaf yields the null long? twice; `a ?? b` returns b = 0L when a is null; n = 0 each round.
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
public class Src: IEnumerable<long?>
  public virtual method GetEnumerator(): owned IEnumerator<long?>
    return new Leaf(null);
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
