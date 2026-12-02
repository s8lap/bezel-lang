//! case: s14_2_8118
//! doc: spec
//! section: 14.2
//! title: Math.Min<Base<int>> admits derived operands whose class lists the witness at Base<int>
//! rule: **T is a class** that lists I (or any interface extending I) in its inheritance clause, that inherits from a class which conforms to I
//! cites: 14.2, 14.5, 5.1
//! expect: run
//! stdout: 1
module Conf;

public class Base<W>: IComparable<Base<W>>
  public K: int;
  public method CompareTo(other: Base<W>): int => this.K - other.K;
end Base;

public class C<U>: Base<U>
  public constructor(k: int) this.K := k; end constructor;
end C;

public class Program
  public static method Main(): int
    using var x := new C<int>(3);
    using var y := new C<int>(1);
    Console.WriteLine(Math.Min<Base<int>>(x, y).K.ToString());
    return 0;
  end Main;
end Program;
