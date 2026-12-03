//! case: s26_4_9962
//! doc: spec
//! section: 26.4
//! title: a field hole on this in a permuted generic extension head formats at the positional type
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 18.5
//! expect: run
//! output: hello
//!   hello/4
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
  public method F(): K => this.b;
  public method S(): string => $"{this.b}/{this.a}";
end extension;

public class Program
  public static method Main()
    using var p := new Pair<int, string>(4, "hello");
    Console.WriteLine(p.F());
    Console.WriteLine(p.S());
  end Main;
end Program;
