//! case: s14_2_9913
//! doc: spec
//! section: 14.2
//! title: a class listing a user interface over IFormattable and declaring the member conforms
//! rule: **T is a class** that lists I (or any interface extending I) in its inheritance clause,
//!   that inherits from a class which conforms to I, or that conforms **implicitly** — every class
//!   conforms to `IDisposable` without listing it ([§28.2](#sec-the-idisposable-contract)).
//!   Implementation may be direct (the class declares the matching members), inherited (a base
//!   class declares them), or compiler-generated (the implicit `Dispose`).
//! cites: 14.2, 11.1, 11.2, 11.8, 2.18
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10659 review's corpus candidates (r46-prod-10659,
//!   corpus-candidates/cand_10659_useriface_declares_member_admit). The USER-INTERFACE half of §14.2
//!   rule 1: the class lists a user interface IMyFmt, and IMyFmt extends IFormattable. The deciding
//!   sentence is §14.2 rule 1 (spec line 2647) — "T is a class that lists I (OR ANY INTERFACE
//!   EXTENDING I) in its inheritance clause ... Implementation may be direct (the class declares the
//!   matching members)" — and the member charged is the one stdlib §2.18 declares for IFormattable,
//!   `method ToString(format: string): string;`. The direct spelling of the same clause is
//!   s14_2_9911.
//!   THE OBSERVATION: the instantiation `Repo<C>` in the field type of `Use` is where the constraint
//!   is checked (§14.2), so the case is RED when the class does not conform.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): the program
//!   compiles, rc=0, and prints `ok`.
//!   THE DELETION TEST: the same program with `ToString(format)` deleted from C is REFUSED, rc=1,
//!   with the diagnostic "type argument `C` does not satisfy the constraint `where T: IFormattable`
//!   (§14.2)" — so the member obligation is load-bearing and the row does not rest on a spelling the
//!   compiler happens to accept.
module Conf;
// trace: §14.2 rule 1 (spec line 2647): "T is a class that lists I (or any interface extending I) in
// its inheritance clause; Implementation may be direct (the class declares the matching members),
// inherited (a base class declares them), or compiler-generated (the implicit `Dispose`)". C lists
// IMyFmt, a user interface that extends IFormattable, and DECLARES `public method ToString(format:
// string): string`, the member stdlib §2.18 declares for IFormattable — so C conforms to IFormattable
// and the substitution C for T at `Repo<C>` satisfies `where T: IFormattable`. The program compiles
// and prints `ok`.
public interface IMyFmt: IFormattable
end IMyFmt;
public class C: IMyFmt
  public method ToString(format: string): string => "x";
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
