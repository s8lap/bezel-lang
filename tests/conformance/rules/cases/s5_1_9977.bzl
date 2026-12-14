//! case: s5_1_9977
//! doc: spec
//! section: 5.1
//! title: a nullable class that conforms to no interface is not implicitly convertible to ISerializer
//! rule: §5.1 (spec line 727) "`S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a present
//!   value converts by the underlying conversion" — and (spec line 738) "A nullable `T?` is none of these kinds: by the
//!   lifting rule above it converts at most to `Object?`, never to `Object` ([§7.1](#sec-non-nullable-and-nullable-types)),
//!   so an un-narrowed `Animal?` is rejected at an `Object` parameter as it is at an `Animal` one" — and §14.2 rule 1
//!   (spec line 2647) "**T is a class** that lists I (or any interface extending I) in its inheritance clause, that
//!   inherits from a class which conforms to I, or that conforms **implicitly** — every class conforms to `IDisposable`
//!   without listing it ([§28.2](#sec-the-idisposable-contract))."
//! cites: 5.1, 7, 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10722
//! notes: Harvested from the #10722 review (r46-rev-10722), probe p20_nullable_source. THE SPEC'S VERDICT: REJECT.
//!   THE DECIDING SENTENCES: a nullable source is converted by the UNDERLYING conversion — `S?` converts to `T?` exactly
//!   where `S` converts to `T` — and it converts at most to the NULLABLE form of the target, never to the non-nullable
//!   one; and the underlying `Sub` lists no interface and inherits from nothing, so §14.2 rule 1 says it conforms to
//!   nothing, and the lift's condition fails as well. Two independent grounds therefore refuse this binding, and the
//!   compiler reports the conformance one: the fix asks the conformance question with the source's nullability
//!   stripped, so the diagnostic it prints is the §5.1 one. The corpus pins the VERDICT, which is what the row states.
//!   MEASURED on the base (this tree, 99aad29b1): the program COMPILES (rc=0) with no diagnostic, and the run dies by
//!   SIGSEGV (exit 139) at the call — the compiler admits what the spec refuses, on both grounds. MEASURED on the
//!   #10722 fix tip (2dc75a654): REFUSED (rc=1) with "the initializer for `s` has a type that is not implicitly
//!   convertible to the target type (§5.1)". Banked `fail` against #10722, turning `pass` when the fix lands.
module Conf;
public class Sub
end Sub;
public class Program
  public static method Main(): int
    var o: Sub? := new Sub();
    var s: ISerializer := o;
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
