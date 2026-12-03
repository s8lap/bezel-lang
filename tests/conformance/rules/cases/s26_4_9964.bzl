//! case: s26_4_9964
//! doc: spec
//! section: 26.4
//! title: repeated and parenthesised permuted-head field holes render at the positional types
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 18.5
//! expect: run
//! output: hello/4
//!   4hello4
//!   hello
//!   9/w
//!   w9w
//!   9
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
  public method H1(): string => $"{this.b}/{this.a}";
  public method H8(): string => $"{(this.b)}";
  public method H9(): string => $"{this.a}{this.b}{this.a}";
end extension;

public class Program
  public static method Main()
    using var p := new Pair<int, string>(4, "hello");
    Console.WriteLine(p.H1());
    Console.WriteLine(p.H9());
    Console.WriteLine(p.H8());
    using var q := new Pair<string, int>("w", 9);
    Console.WriteLine(q.H1());
    Console.WriteLine(q.H9());
    Console.WriteLine(q.H8());
  end Main;
end Program;
