//! case: s5_1_9974
//! doc: spec
//! section: 5.1
//! title: a class that conforms to no interface is not implicitly convertible to IDeserializable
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
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p07_IDeserializable. THE SPEC'S VERDICT: REJECT.
//!   THE DECIDING SENTENCES: §5.1's reference-conversion row admits a class at an interface slot only if the class
//!   "implements or conforms to" that interface, and §14.2 rule 1 says a class conforms only if it lists the interface
//!   (or an interface extending it) in its inheritance clause, or inherits from a class that conforms to it, or conforms
//!   implicitly — which that same sentence limits to `IDisposable`. `Sub` lists no interface and inherits from nothing,
//!   so it conforms to no interface at all and the conversion at the binding does not exist. The four §2.14 heads are
//!   treated alike, so this row is the IDeserializable member of the family whose ISerializer member is s5_1_9970.
//!   MEASURED on the base (this tree, 99aad29b1): the program COMPILES (rc=0) and runs to exit 0, printing `done` — the
//!   compiler admits what the spec refuses. MEASURED on the #10722 fix tip (2dc75a654): REFUSED (rc=1) with "the
//!   initializer for `s` has a type that is not implicitly convertible to the target type (§5.1)". The row pins a
//!   verdict the shipping compiler does not yet produce: banked `fail` against #10722, turning `pass` when the fix
//!   lands.
module Conf;
public class Sub
end Sub;
public class Program
  public static method Main(): int
    var s: IDeserializable := new Sub();
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
