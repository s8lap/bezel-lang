//! case: s14_2_8608
//! doc: spec
//! section: 14.2
//! title: a member read through a chained type-parameter bound has the bound's type
//! rule: A constraint whose bound is another type parameter — of the same
//!   declaration, or of the enclosing type — is grammatical and has subtype
//!   semantics: a substitution S for `T` satisfies `where T: U` exactly when S
//!   is non-nullable and is a subtype of the substitution for `U` — identical to
//!   it, a class derived from a class substitution (§12), or a type conforming to
//!   an interface substitution.
//! cites: 14.2, 12
//! expect: run
//! output: n
//! notes: r49-10907 corpus-candidates/plain_chain.bzl — the #10878 shape at a
//!   chained bound: `where U: PL` and `where T: U`, so the `T`-typed value is a
//!   `PL` inside the body and its member is reached.
module P;
public class PL
  public method N(): string => "n";
end PL;
public class PD: PL
end PD;
public class G
  public static method L<U, T>(x: T, u: U): string where U: PL where T: U => x.N();
end G;
public class Program
  public static method Main(): int
    using var x := new PD();
    using var u := new PL();
    Console.WriteLine(G.L(x, u));
    return 0;
  end Main;
end Program;
