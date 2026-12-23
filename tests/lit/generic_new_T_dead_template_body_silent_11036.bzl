// fix #11036 (codegen, LlvmBackend_Exprs2.cpp Emitter::lowerNew, v0.375):
// the abstract-generic-body `new T()` shape must be SILENT.
//
// This control REPLACES the sibling that pinned the old text
// (tests/lit/generic_new_T_dead_template_body_warns_2477.bzl, deleted by
// this fix): that test pinned the #2477 diagnostic — "internal: codegen
// cannot construct 'new T()' in the dead abstract template body: no
// monomorphization binding exists for this type parameter" — which told a
// user who wrote a VALID program that the compiler could not construct
// something it is not supposed to construct there.
//
// WHY THE SHAPE IS VALID. §14.2 (v0.375) admits `new T()` in a generic body
// under `where T: new()`, and §17.7 (v0.375) restates the equivalence —
// "§14.2's generic-body equivalence (`new T()` ≡ `default(T)` for a value
// substitution under `where T: new()`)". The generic body's `new T()` is
// therefore legal, and the compiler's job is to lower it per instantiation:
// a CLASS substitution constructs (§14.2: "for a class substitution produces
// an owned reference via the class's parameterless constructor"), a VALUE-type
// substitution is the DEFAULT value (§14.2: "for records the zero-valued
// record; for enums the zero value"), and a NULLABLE value type is `null`
// (§14.2: "A nullable value type … is always defaultable, so it satisfies the
// constraint, and `new T()` there is `null`").
//
// WHAT THE OLD TEXT REPORTED, AND WHY IT WAS A FALSE ALARM.
//
//  * The #2477 note came from the DEAD TEMPLATE body — the unspecialized
//    `bz$M.Factory$Make`, which by §14.1 ("an instantiation is the constructed
//    type or constructed member obtained by substituting type arguments") is
//    NOT an instantiation. An abstract type parameter has no construction
//    there; that is the definition of a template, not a defect of the
//    program.
//  * The #2491 note ("internal: return-value expression failed to lower to a
//    value (degraded to a zero/null return value)") came from the LIVE
//    SPECIALIZATION, and it was NOT a false alarm: the specialization's
//    `new T()` at the value-type substitution `int` really did fail to lower
//    (the bare type parameter has no constructor and the substitution
//    resolution did not reach the value-type arm), so the return degraded to
//    the zero/null fallback. §14.2 says that value is `default(int)` — the
//    zero — so the specialization now lowers it as the default value.
//  * The same fall-through at an ENUM substitution was worse than a note: the
//    degraded POINTER null did not match the enum's i32 return type and the
//    compile died with "Function return type does not match operand type of
//    return inst!" — a VALID program did not compile at all.
//  * The same fall-through at the `Object` substitution degraded to a null
//    POINTER instead of a fresh instance: §14.2's class arm applies to
//    `Object` too (a class with an implicit public parameterless constructor,
//    §22.7).
//  * The same fall-through at a RECORD substitution left the record on its
//    CONSTRUCTION path, so `new T()` ran the record's initializers and its
//    constructor — §9.2 (v0.375) forbids that: "`default(R)` runs no
//    initializer, and neither does `new T()` in a generic body at a
//    value-type substitution, which is `default(T)` (§14.2)". At a NULLABLE
//    record the same path produced a record where §14.2 requires `null`.
//
// The program below covers every shape in one compile: the class-bound
// template body (`using var t := new T();`, whose `new T()` has no
// construction in the dead template), the value-bound specialization
// (`Program.Make<int>()`, whose `new T()` is `default(int)`), the enum
// specialization (`Program.Make<Level>()`, whose `new T()` is the enum's zero
// value), the record specialization (`Program.Make<Limits>()`, whose `new T()`
// is the zero-valued record and runs NO initializer), the nullable-record
// specialization (`Program.MakeNull<Point?>()`, whose `new T()` is `null`) and
// the `Object` specialization (`Program.MakeObj<Object>()`, whose `new T()`
// is a fresh instance). On the base (r30-c1 at 19c4f6d68) this program
// printed SIX `internal:` lines — four #2477 notes and two #2491 degrade
// notes — and the enum specialization did not compile at all; with this fix
// it prints none.
//
// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no
// diagnostics.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M; class Widget public constructor() end constructor; destructor end destructor; end Widget; static class Factory public static method Make<T>(): int where T: class, new() using var t := new T(); return 1; end Make; end Factory; public enum Level Zero := 0, Low := 1; end Level; public record Limits public Retries: int := 3; end Limits; public record Point(X: int, Y: int); public class Program public static method Make<T>(): T where T: value, new() return new T(); end Make; public static method MakeObj<T>(): owned T where T: class, new() return new T(); end MakeObj; public static method MakeNull<T>(): bool where T: new() using var t: T := new T(); return t = null; end MakeNull; public static method Main() Console.WriteLine(Program.Make<int>()); Console.WriteLine(Program.Make<Level>()); Console.WriteLine(Program.Make<Limits>().Retries); Console.WriteLine(Program.MakeNull<Point?>()); using var o := Program.MakeObj<Object>(); Console.WriteLine(o <> null); end Main; end Program;

// NODIAG-NOT: error
// NODIAG-NOT: warning
// NODIAG-NOT: internal:
// NODIAG-NOT: #2477
// NODIAG-NOT: #2491
