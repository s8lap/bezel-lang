//! case: s14_2_0914
//! doc: spec
//! section: 14.2
//! title: a where-T-value parameter forwarded through two method levels is admitted
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2, 3.6
//! expect: run
//! output: a
//!   7
//!   42
//!   True
//!   2.5
//! notes: Harvested from the #9585 review (rev-m09m13, probe cand_s14_2_value_fwd_method). The type
//!   argument of `G.Id<T>` and `G.Fwd<T>` inside `Fwd<T>` / `Fwd2<T>` is a type parameter carrying
//!   `where T: value`, the same derived-property constraint the callee requires, so 14.2 case 1 admits
//!   it. Trace. Fwd2<P>(P("a", 7)) returns the record: Name a, Age 7. Fwd2<int>(42) is 42; the enum
//!   value E.B round-trips and compares equal (True); the double 2.5 prints 2.5. Rejecting twins:
//!   s14_2_0916 (unconstrained forwarder), s14_2_0917 (class-constrained forwarder).
module Conf;

public record P(Name: string, Age: int);

public enum E
  A,
  B;
end E;

public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Fwd<T>(x: T): T where T: value => G.Id<T>(x);
  public static method Fwd2<T>(x: T): T where T: value => G.Fwd<T>(x);
end G;

public class Program
  public static method Main()
    var p := G.Fwd2<P>(new P("a", 7));
    Console.WriteLine(p.Name);
    Console.WriteLine(p.Age);
    Console.WriteLine(G.Fwd2<int>(42));
    Console.WriteLine(G.Fwd2<E>(E.B) = E.B);
    Console.WriteLine(G.Fwd2<double>(2.5));
  end Main;
end Program;
