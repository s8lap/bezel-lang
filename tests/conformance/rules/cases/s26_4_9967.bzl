//! case: s26_4_9967
//! doc: spec
//! section: 26.4
//! title: a permuted-head member's typed parameter of the head type reads its fields at the positional types
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 18.5
//! expect: run
//! output: hello/4
//! notes: Admitting control from the #10169 review (rev-m109): the hole's operand is a typed parameter, not `this`.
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
  public method S(q: Pair<V, K>): string => $"{q.b}/{q.a}";
end extension;

public class Program
  public static method Main()
    using var p := new Pair<int, string>(4, "hello");
    Console.WriteLine(p.S(p));
  end Main;
end Program;
