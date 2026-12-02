//! case: s29_1_9941
//! doc: spec
//! section: 29.1
//! title: a leaf override of Current over a generic mid-class override is the one a for loop reads
//! rule: `Current` returns the element at the current position.
//! cites: 29.1, 12.1
//! expect: run
//! stdout: 28 28 28
//! issue: 10076
//! notes: Harvested from the rev-c33 (#10076) review (probe s14_leaf_override_over_generic_mid_current; control, green on base and with the fix)
module Conf;
// trace: the enumerator is a Leaf holding Pair(5000000000, 7). Two MoveNext successes. The loop reads the most-derived override, Leaf.Current = Pair(7, 7) (Mid's would give (5000000000, 5000000000), AbsG's (5000000000, 7)). Each element adds 7 + 7 = 14, so a pass sums 28; the line is '28 28 28'.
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
  public virtual method Current(): T => _t;
end AbsG;
public abstract class Mid<U>: AbsG<Pair<U>>
  public constructor(t: Pair<U>)
    base(t);
  end constructor;
  public override method Current(): Pair<U> => new Pair<U>(_t.A, _t.A);
end Mid;
public class Leaf: Mid<long>
  public constructor(t: Pair<long>)
    base(t);
  end constructor;
  public override method Current(): Pair<long> => new Pair<long>(_t.B, _t.B);
end Leaf;
public class Src: IEnumerable<Pair<long>>
  public virtual method GetEnumerator(): owned IEnumerator<Pair<long>>
    return new Leaf(new Pair<long>(5000000000L, 7L));
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<3 do
      var d := new Src();
      var n: long := 0;
      for var x in d do
        n := n + x.A + x.B;
      end for;
      if r > 0 then
        line := line + " ";
      end if;
      line := line + n.ToString();
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
