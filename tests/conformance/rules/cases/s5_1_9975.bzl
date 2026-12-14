//! case: s5_1_9975
//! doc: spec
//! section: 5.1
//! title: a class that conforms to no interface is not implicitly convertible to ISerializer at an argument
//! rule: §5.1 (spec line 739) "**a type to an interface it implements or conforms to**: classes by declaration or
//!   inheritance ([§11.2](#sec-interface-declaration), including the compiler-generated `IDisposable`,
//!   [§28.2](#sec-the-idisposable-contract))" — and §14.2 rule 1 (spec line 2647) "**T is a class** that lists I (or any
//!   interface extending I) in its inheritance clause, that inherits from a class which conforms to I, or that conforms
//!   **implicitly** — every class conforms to `IDisposable` without listing it ([§28.2](#sec-the-idisposable-contract)).
//!   Implementation may be direct (the class declares the matching members), inherited (a base class declares them), or
//!   compiler-generated (the implicit `Dispose`)."
//! cites: 5.1, 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10722
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p18_argument_site. THE SPEC'S VERDICT: REJECT.
//!   THE DECIDING SENTENCES: §5.1's reference-conversion row admits a class at an interface slot only if the class
//!   "implements or conforms to" that interface, and §14.2 rule 1 says a class conforms only if it lists the interface
//!   (or an interface extending it) in its inheritance clause, or inherits from a class that conforms to it, or conforms
//!   implicitly — which that same sentence limits to `IDisposable`. `Sub` lists no interface and inherits from nothing,
//!   so it conforms to no interface at all. §5.1's row is the same row wherever the conversion is written, so the
//!   ARGUMENT position carries the same refusal the binding of s5_1_9970 carries — this row is that position's member.
//!   MEASURED on the base (this tree, 99aad29b1): the program COMPILES (rc=0) with no diagnostic, and the run dies by
//!   SIGSEGV (exit 139) at the call inside the callee. MEASURED on the #10722 fix tip (2dc75a654): REFUSED (rc=1) with
//!   "the argument `s` to call to `Take` has a type that is not implicitly convertible to the target type (§5.1)". The
//!   row pins a verdict the shipping compiler does not yet produce: banked `fail` against #10722, turning `pass` when
//!   the fix lands.
module Conf;
public class Sub
end Sub;
public class Program
  public static method Take(s: ISerializer): int
    s.WriteString("ab");
    return 0;
  end Take;
  public static method Main(): int
    Console.WriteLine(Take(new Sub()));
    return 0;
  end Main;
end Program;
