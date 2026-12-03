//! case: s26_4_9963
//! doc: spec
//! section: 26.4
//! title: permuted-head field holes render each field at its positional type across six type pairs
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 18.5, 8.5
//! expect: run
//! output: Trues
//!   sFalse
//!   5c
//!   c7
//!   12.5
//!   2.51
//! notes: Harvested from the #10169 review (rev-m109). The head `Pair<V, K>` binds V to Pair's first argument and K to its second, so the
//!   class's field `a: K` reads at the head's V and `b: V` at the head's K.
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
  public method A(): string => $"{this.a}";
  public method B(): string => $"{this.b}";
end extension;

public class Program
  public static method Main()
    using var p1 := new Pair<bool, string>(true, "s");
    using var p2 := new Pair<string, bool>("s", false);
    using var p3 := new Pair<long, char>(5L, 'c');
    using var p4 := new Pair<char, long>('c', 7L);
    using var p5 := new Pair<int, double>(1, 2.5);
    using var p6 := new Pair<double, int>(2.5, 1);
    Console.WriteLine(p1.A() + p1.B());
    Console.WriteLine(p2.A() + p2.B());
    Console.WriteLine(p3.A() + p3.B());
    Console.WriteLine(p4.A() + p4.B());
    Console.WriteLine(p5.A() + p5.B());
    Console.WriteLine(p6.A() + p6.B());
  end Main;
end Program;
