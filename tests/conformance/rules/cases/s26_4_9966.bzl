//! case: s26_4_9966
//! doc: spec
//! section: 26.4
//! title: a renamed head Pair<P, Q> keeps field holes rendering at the receiver's arguments
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 18.5
//! expect: run
//! output: hello/4
//! notes: Admitting control from the #10169 review (rev-m109): no head name collides with the class's own parameters.
module Conf;

public class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

extension Pair<P, Q>
  public method S(): string => $"{this.b}/{this.a}";
end extension;

public class Program
  public static method Main()
    using var p := new Pair<int, string>(4, "hello");
    Console.WriteLine(p.S());
  end Main;
end Program;
