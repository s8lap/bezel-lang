//! case: s14_2_8606
//! doc: spec
//! section: 14.2
//! title: a member read through a class bound has the bound's type
//! rule: Non-nullable subtypes of `SomeClass` (the class itself and its
//!   descendants). … An instantiation of a generic declaration is the
//!   constructed type or constructed member obtained by substituting type
//!   arguments for its type parameters
//! cites: 14.2, 12
//! expect: run
//! output: 7
//! notes: r49-10907 corpus-candidates/base_int.bzl — the #10878 shape: a
//!   member read through a class bound has its type at the bound, so `x.Get()`
//!   on a `T` bounded by `Base<int>` is `int`.
module P;
public class Base<W>
  public V: W;
  public constructor(v: W) V := v; end constructor;
  public virtual method Get(): W => this.V;
end Base;
public class D: Base<int>
  public constructor(v: int) base(v); end constructor;
end D;
public class G
  public static method L<T>(x: T): int where T: Base<int> => x.Get();
end G;
public class Program
  public static method Main(): int
    using var x := new D(7);
    Console.WriteLine(G.L(x));
    return 0;
  end Main;
end Program;
