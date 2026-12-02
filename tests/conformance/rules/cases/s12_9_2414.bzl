//! case: s12_9_2414
//! doc: spec
//! section: 12.9
//! title: Math.Min<Box<int>> over a Box<string> operand is refused: generic instantiations are invariant
//! rule: Classes, records, and concrete generic types are always invariant
//! cites: 12.9, 5.1, 14.5
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 10171
module Conf;

public class Box<V>: IComparable<Box<V>>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Box<V>): int => this.K - other.K;
end Box;

public class Program
  public static method Main(): int
    using var a := new Box<int>(3);
    using var b := new Box<string>(1);
    Console.WriteLine(Math.Min<Box<int>>(a, b).K.ToString());
    return 0;
  end Main;
end Program;
