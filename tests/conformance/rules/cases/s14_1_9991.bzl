//! case: s14_1_9991
//! doc: spec
//! section: 14.1
//! title: a nullable reference type argument through a generic ancestor keeps its nullability
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 7.1
//! expect: run
//! stdout: 4
//! issue: 10051
//! notes: Harvested from rev-m85 (#10051) probes; the reviewer's sentences were paraphrased, so the rule: is taken verbatim from the spec.
module Conf;
// trace: Mid<string> gives AbsG<string?>, so Leaf is an IEnumerator<string?>; Current is "mm" twice, Length 2 each, n = 4.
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
public class Leaf: Mid<string>
  public constructor(t: string?) base(t); end constructor;
end Leaf;
public class Src: IEnumerable<string?>
  public virtual method GetEnumerator(): owned IEnumerator<string?>
    return new Leaf("mm");
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    for var r in 0..<3 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + (x ?? "").Length; end for;
      Console.WriteLine(n.ToString());
    end for;
  end Main;
end Program;
