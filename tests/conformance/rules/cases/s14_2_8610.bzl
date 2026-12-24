//! case: s14_2_8610
//! doc: spec
//! section: 14.2
//! title: a transitive descendant satisfies a class bound
//! rule: `where T: SomeClass` | Non-nullable subtypes of `SomeClass` (the
//!   class itself and its descendants). Class types only; interfaces do not
//!   extend classes in Bezel. (§14.2 constraint table, v0.376)
//! cites: 14.2, 12
//! expect: run
//! output: abc
//! notes: r49-10907 corpus-candidates/c_base.bzl — the #10878 lane: a
//!   descendant two levels down (`D2: D`, `D: Base<string>`) is a subtype of
//!   `Base<string>`, so the bound is satisfied, and the member read through
//!   the bound has the bound's type argument — `string`, not `long`.
module P;
public class Base<W>
  public V: W;
  public virtual method Get(): W => this.V;
  public constructor(v: W) this.V := v; end constructor;
end Base;
public class D: Base<string>
  public constructor(v: string) base(v); end constructor;
end D;
public class D2: D
  public constructor(v: string) base(v); end constructor;
end D2;
public class G
  public static method L<T>(x: T): string where T: Base<string> => x.Get();
end G;
public class Program
  public static method Main(): int
    using var x := new D2("abc");
    Console.WriteLine(G.L(x));
    return 0;
  end Main;
end Program;
