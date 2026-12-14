//! case: s14_2_9912
//! doc: spec
//! section: 14.2
//! title: a class that inherits ToString(format) from a base class conforms at that bound
//! rule: **T is a class** that lists I (or any interface extending I) in its inheritance clause,
//!   that inherits from a class which conforms to I, or that conforms **implicitly** — every class
//!   conforms to `IDisposable` without listing it ([§28.2](#sec-the-idisposable-contract)).
//!   Implementation may be direct (the class declares the matching members), inherited (a base
//!   class declares them), or compiler-generated (the implicit `Dispose`).
//! cites: 14.2, 11.1, 11.2, 11.8, 2.18
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10659 review's corpus candidates (r46-prod-10659,
//!   corpus-candidates/cand_10659_class_inherits_member_admit). The INHERITED half of §14.2 rule 1:
//!   the class itself declares no member, and the base class does. The deciding sentence is §14.2
//!   rule 1 (spec line 2647) — "Implementation may be direct (the class declares the matching
//!   members), INHERITED (a base class declares them), or compiler-generated (the implicit
//!   `Dispose`)" — and the member charged is the one stdlib §2.18 declares for IFormattable,
//!   `method ToString(format: string): string;`. The DIRECT half is s14_2_9911.
//!   THE OBSERVATION: the instantiation `Repo<C>` in the field type of `Use` is where the constraint
//!   is checked (§14.2), so the case is RED when the class does not conform.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): the program
//!   compiles, rc=0, and prints `ok`.
//!   THE DELETION TEST: the same program with `ToString(format)` deleted from the base class is
//!   REFUSED, rc=1, with the diagnostic "type argument `C` does not satisfy the constraint `where T:
//!   IFormattable` (§14.2)" — so the inherited member is load-bearing, and the row does not rest on
//!   a spelling the compiler happens to accept.
module Conf;
// trace: §14.2 rule 1 (spec line 2647): "Implementation may be direct (the class declares the
// matching members), inherited (a base class declares them), or compiler-generated (the implicit
// `Dispose`)". C lists IFormattable and inherits `public method ToString(format: string): string`
// from Base, so C conforms to IFormattable and the substitution C for T at `Repo<C>` satisfies
// `where T: IFormattable`. The program compiles and prints `ok`.
public class Base
  public method ToString(format: string): string => "x";
end Base;
public class C: Base, IFormattable
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
