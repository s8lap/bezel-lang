//! case: s14_2_8609
//! doc: spec
//! section: 14.2
//! title: a class with another type argument does not satisfy a class bound
//! rule: `where T: SomeClass` | Non-nullable subtypes of `SomeClass` (the
//!   class itself and its descendants). Class types only; interfaces do not
//!   extend classes in Bezel. (§14.2 constraint table, v0.376)
//! cites: 14.2, 12
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: r49-10907 corpus-candidates/c_base.bzl — the #10878 lane's
//!   negative arm: `DL` derives from `Base<long>`, so it is a descendant of
//!   `Base<long>` and not of `Base<string>`, and the instantiation is refused.
//!   The accepting twin is s14_2_8606.
//!   The instantiation names the argument and the constraint, and an
//!   argument that is not such a subtype does not satisfy the constraint.
module P;
public class Base<W>
  public V: W;
  public virtual method Get(): W => this.V;
  public constructor(v: W) this.V := v; end constructor;
end Base;
public class DL: Base<long>
  public constructor(v: long) base(v); end constructor;
end DL;
public class G
  public static method L<T>(x: T): string where T: Base<string> => x.Get();
end G;
public class Program
  public static method Main(): int
    using var x := new DL(7);
    Console.WriteLine(G.L(x));
    return 0;
  end Main;
end Program;
