//! case: s5_1_9971
//! doc: spec
//! section: 5.1
//! title: a class that conforms to no interface is not implicitly convertible to a user interface at a binding
//! rule: §5.1 (v0.361) lists the implicit reference conversion "a type to an interface it implements or conforms
//!   to": classes by declaration or inheritance — and §14.2 rule 1 (v0.361) reads the conformance a class must
//!   have: "T is a class that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I, or that conforms implicitly".
//! cites: 5.1, 11.2, 14.2
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: The ordinary-path twin of s5_1_9970, and the CONTROL the #10244 harvest's review measured on both legs:
//!   the same thirteen-member interface stdlib §2.14 declares, but declared HERE — the two legs of the pair differ
//!   in exactly one thing, where the interface comes from. THE SPEC'S VERDICT: REJECT. The compiler refuses this
//!   program today, so this is an ordinary GREEN reject row (banked `pass`).
//!   The pair with s5_1_9970 is what shows the #10709 divergence is PATH-SPECIFIC and not a general
//!   over-permissiveness: the ordinary path refuses, the stdlib-interface path admits the program and it then
//!   SEGFAULTS. (The corpus already pins the ordinary path at a one-member interface — s5_1_0118, whose class
//!   declares a member that is not the interface's; this row is the thirteen-member twin, so the pair with
//!   s5_1_9970 differs in one thing only.)
//!   The accepting twin of this row — the same program with the class declaring the interface's thirteen members —
//!   is measured below and is NOT a corpus row: the review's harvest list named this shape, and the brief's
//!   harvest list for this lane is the three rows it names.
//!   The `as`-route divergence at a set-erasing position (s28_3_8_9826, #8772) is a DIFFERENT rule (§28.3.8's
//!   set-erasing positions), not this one.
module Conf;
// trace: IFace declares the thirteen members stdlib §2.14 (v0.361) declares for ISerializer — WriteInt(long),
// WriteUInt(ulong), WriteFloat(double), WriteDecimal(decimal), WriteBool(bool), WriteString(string),
// WriteChar(char), WriteNull(), BeginObject(int), WriteFieldName(string), EndObject(), BeginArray(int),
// EndArray() — and Sub implements no interface at all and declares no member. §14.2 rule 1 (v0.361) reads a
// class's conformance to I from its inheritance clause (or from a base class that conforms, or from the
// compiler-generated IDisposable): "T is a class that lists I (or any interface extending I) in its inheritance
// clause, that inherits from a class which conforms to I, or that conforms implicitly". Sub lists nothing, so it
// does not conform to IFace. §5.1's implicit reference conversion — "a type to an interface it implements or
// conforms to" — therefore has no subject to fire on: the initializer's type is not implicitly convertible to the
// binding's declared type, and the binding is a compile error at the initializer.
// MEASURED on the staging tip 5798c8817 (bezelc r43-c81a9e5f-878-g5798c8817, built in this lane's worktree): the
// program is REFUSED, rc=1, the diagnostic reading "the initializer for `s` has a type that is not implicitly
// convertible to the target type (§5.1)" — byte-identical to the stdlib-interface leg's diagnostic at
// s5_1_9970's control.
// THE MUTANT: the same program with the class CONFORMING — `class Sub: IFace` declaring the thirteen members — is
// the accepting twin: it compiles, rc=0, and prints `str:ab` / `done`, so it differs from the case in the compile
// rc and is a well-behaved program. A second variant — a class declaring `WriteString` but NOT listing `IFace` —
// was also measured: it is REFUSED, rc=1, with the same §5.1 diagnostic, which agrees with §14.2 rule 1's reading
// (the conformance comes from the inheritance clause), so the listing is load-bearing and the row is not resting on
// a spelling the compiler happens to accept.
// THE DELETION TEST: delete the binding (and with it the call that needs `s`) and the remainder — the interface
// `IFace`, the class `Sub` and the `Console.WriteLine("done")` — compiles, so this case has one ground for
// rejection and no second.
public interface IFace
  method WriteInt(value: long);
  method WriteUInt(value: ulong);
  method WriteFloat(value: double);
  method WriteDecimal(value: decimal);
  method WriteBool(value: bool);
  method WriteString(value: string);
  method WriteChar(value: char);
  method WriteNull();
  method BeginObject(fieldCount: int);
  method WriteFieldName(name: string);
  method EndObject();
  method BeginArray(elementCount: int);
  method EndArray();
end IFace;
public class Sub
end Sub;
public class Program
  public static method Main(): int
    var s: IFace := new Sub();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
