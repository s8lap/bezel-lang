//! case: s5_1_9970
//! doc: spec
//! section: 5.1
//! title: a class that conforms to no interface is not implicitly convertible to one at a binding
//! rule: §5.1 (v0.361) lists the implicit reference conversion "a type to an interface it implements or conforms
//!   to": classes by declaration or inheritance — and §14.2 rule 1 (v0.361) reads the conformance a class must
//!   have: "T is a class that lists I (or any interface extending I) in its inheritance clause, that inherits from a
//!   class which conforms to I, or that conforms implicitly".
//! cites: 5.1, 11.2, 14.2, 2.14
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10709
//! notes: Harvested from the #10244 harvest's review (r46-rev-harvest-10244, §11 harvest list, probe
//!   defect_iserializer) — the binding-site half of the §5.1 reference-conversion rule, at the stdlib-interface
//!   path. THE SPEC'S VERDICT: REJECT. THE COMPILER ADMITS THE PROGRAM AND IT THEN SEGFAULTS (exit 139), so this
//!   is a KNOWN-DIVERGENT row, banked `fail #10709` — the issue asks for a corpus row and this is it. The
//!   ordinary-path twin, the same class at a USER interface, is s5_1_9971, and the compiler refuses that one: the
//!   pair is the corpus's own idiom for a divergence between two paths.
//!   The accepting twin of this row is s11_2_9803 — the same class declaring the whole thirteen-member surface.
//!   The `as`-route divergence at a set-erasing position (s28_3_8_9826, #8772) is a DIFFERENT rule
//!   (§28.3.8's set-erasing positions), not this one.
module Conf;
// trace: stdlib §2.14 (v0.361) declares ISerializer's thirteen members — WriteInt(long), WriteUInt(ulong),
// WriteFloat(double), WriteDecimal(decimal), WriteBool(bool), WriteString(string), WriteChar(char), WriteNull(),
// BeginObject(int), WriteFieldName(string), EndObject(), BeginArray(int), EndArray() — and Sub lists no interface
// at all and declares no member. §14.2 rule 1 (v0.361) reads a class's conformance to I from its inheritance
// clause (or from a base class that conforms, or from the compiler-generated IDisposable): "T is a class that lists
// I (or any interface extending I) in its inheritance clause, that inherits from a class which conforms to I, or
// that conforms implicitly". Sub lists nothing, so it does not conform to ISerializer. §5.1's implicit reference
// conversion — "a type to an interface it implements or conforms to" — therefore has no subject to fire on: the
// initializer's type is not implicitly convertible to the binding's declared type, and the binding is a compile
// error at the initializer.
// MEASURED on the staging tip 5798c8817 (bezelc r43-c81a9e5f-878-g5798c8817, built in this lane's worktree): the
// program COMPILES, rc=0 — and SEGFAULTS when run, exit 139, printing nothing. The fault is at the CALL: the same
// program with the call `s.WriteString("ab")` deleted was measured to compile and to print `done` with no crash, so
// the crash is the NULL dispatch through an interface the class never implemented, not the binding itself. That is
// the divergence #10709 records, and it is why the row is banked `fail` and NOT edited to match the compiler.
// THE MUTANT: the same program with the class CONFORMING — `class Sub: ISerializer` declaring the whole
// thirteen-member surface — was measured to compile (rc=0) and to print `str:ab` / `done` with no crash, so it is a
// well-behaved program whose observable DIFFERS from the case's in the printed stdout (the case prints nothing and
// faults). The cross-path control, the ordinary-interface twin s5_1_9971, was measured to be REFUSED, rc=1, with
// the diagnostic "the initializer for `s` has a type that is not implicitly convertible to the target type (§5.1)"
// — a clean refusal, not a crash.
// THE DELETION TEST: delete the binding (and with it the call that needs `s`) and the remainder — the class `Sub`
// and the `Console.WriteLine("done")` — compiles, so this case has one ground for rejection and no second.
public class Sub
end Sub;
public class Program
  public static method Main(): int
    var s: ISerializer := new Sub();
    s.WriteString("ab");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
