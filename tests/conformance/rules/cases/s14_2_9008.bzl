//! case: s14_2_9008
//! doc: spec
//! section: 14.2
//! title: a generic method reads a string member of a derived argument through its class bound
//! rule: Non-nullable subtypes of `SomeClass` (the class itself and its descendants).
//! cites: 14.2, 14.1
//! expect: run
//! output: abc
//! issue: 10907
//! notes: Harvested from the rv-10019 review.
module Conf;
public class Base<W>
  public V: W;
  public virtual method Get(): W => this.V;
  public constructor(v: W) this.V := v; end constructor;
end Base;
public class D: Base<string>
  public constructor(v: string) base(v); end constructor;
end D;
public class G
  public static method L<T>(x: T): string where T: Base<string> => x.Get();
end G;
public class Program
  public static method Main(): int
    using var x := new D("abc");
    Console.WriteLine(G.L(x));
    return 0;
  end Main;
end Program;
