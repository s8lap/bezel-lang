//! case: s26_4_9965
//! doc: spec
//! section: 26.4
//! title: an alignment and a format spec on a permuted-head field hole use the positional double type
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 18.5
//! expect: run
//! output: 2.50
//!   [   2.5]
//! notes: Harvested from the #10169 review (rev-m109). The head `Pair<V, K>` binds V to Pair's first argument and K to its second, so the
//!   class's field `a: K` reads at the head's V and `b: V` at the head's K.
//!   A format spec dispatches to ToString(format) of the operand's own type, so it needs the positional double type.
module Conf;

public class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

extension Pair<V, K>
  public method H6(): string => $"{this.a:F2}";
  public method H7(): string => $"[{this.a,6:F1}]";
end extension;

public class Program
  public static method Main()
    using var p := new Pair<double, string>(2.5, "hello");
    Console.WriteLine(p.H6());
    Console.WriteLine(p.H7());
  end Main;
end Program;
