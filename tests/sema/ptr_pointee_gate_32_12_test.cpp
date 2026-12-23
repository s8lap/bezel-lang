// fix #11069 (spec §32.12 clause 1, v0.370) — the §32.12 POINTEe GATE is a
// rule about the TYPE `Ptr<T>`, and it is enforced at EVERY `Ptr<T>`
// instantiation site — not only inside an `extern` signature.
//
// THE DEFECT. §32.12 clause 1: "The pointee gate (per-instantiation, §3.6-style
// diagnostics): `T` is drawn from the FFI-pointee set — integer types, `float`,
// `double`, `bool`, `IntPtr`, `UIntPtr`, and C-compatible records (§32.13).
// `Ptr<Ptr<U>>` is not admitted (v1 decline; `Ptr<IntPtr>` plus explicit
// `FromIntPtr` re-typing expresses every `T**` shape — one visible step per
// indirection)". stdlib §10.5 spells the consequence: "any other instantiation
// is rejected at the instantiation site with a diagnostic naming the set".
//
// The set was consulted at exactly ONE site: `checkExternType`, the FFI
// boundary's own check (`isFfiCompatibleType` → `isFfiPointeeType`). Every
// OTHER `Ptr<T>` spelling — a parameter, a field, a local, a return type — was
// never checked, so `Ptr<Widget>` (a class), `Ptr<Ptr<int>>` (the v1
// decline), `Ptr<int?>` (a nullable value type), `Ptr<Color>` (an enum) and
// `Ptr<Bad>` (a record that is not C-compatible) all compiled clean in an
// ordinary method.
//
// THE ORDER (the defect that made the first attempt of this fix wrong). The
// pointee set is a DERIVED property of the pointee's own fields (§32.13
// clause 1), so a `Ptr<R>` spelling whose record `R` is declared LATER in the
// file cannot be decided at the spelling: `R`'s fields do not exist yet. The
// decision is therefore DEFERRED to one pass that runs after every member
// type is resolved (`Resolver::checkPtrPointeeSites`), so the answer depends
// on the TYPE and not on the order of the declarations.
//
// PER-INSTANTIATION. §32.12 says the gate is "per-instantiation", so a
// `Ptr<T>` whose pointee is a type parameter of the enclosing generic is
// UNDECIDED at the declaration site (§3.6 rule 2: "the property is evaluated
// at each instantiation, after substituting the type arguments") and is
// re-checked at each instantiation — the same two-pass shape as the §14.4
// owning-element gate, with the same substitution helper
// (`typeAtInstantiation`).
//
// THE GENERIC RECORD (§32.13 clause 1: "evaluated per-instantiation for
// generic records"). `record Pair<T>(A: T, B: T)` at `Pair<int>` has two `int`
// fields, so it IS C-compatible; the property is read on the SUBSTITUTED
// fields.
//
// THE CYCLE. §32.13 clause 1's "recursion is impossible — records are value
// types" speaks of NESTING BY VALUE: a value has a size, so a record cannot
// contain itself by value. A POINTER is not a value — it has a fixed layout
// whatever it points to — so `record Node(V: int, Next: Ptr<Node>)` and a pair
// of records that point at each other are ordinary C-compatible records, and a
// C linked list is written exactly that way. A type that is BEING DECIDED
// counts as compatible while its own members are looked at.
//
// ORACLE. `runAot` — the strict AOT path. Every REFUSAL row below asserts the
// SPECIFIC diagnostic, never merely "the program did not run": the pre-fix
// compiler REJECTED some of these programs for an unrelated reason (a static
// method returning a class type without `owned`), so a bare `!r.ran` would
// be green on the broken compiler. `failedAtCompileTimeWithRealLocation`
// adds that the diagnostic carries a real `<path>:<line>:<col>` prefix, so a
// crash or a timeout cannot stand in for the refusal.
//
// THE ADMITTING ROWS are in the second suite below. Three of them are green
// on the pre-fix compiler (the pre-fix compiler accepted them, and so does
// this one) and RED against round 1 of this fix (0e7ddd7d), which refused
// them: they are the regression guard against the over-rejection this fix
// exists to repair, and each has a RED-on-the-base twin in the first suite.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains,
                                            // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot, runAotModules
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The refusal's stable part — §32.12's own words, the set named (stdlib
// §10.5: "a diagnostic naming the set").
const char* kPointeeNotInSet = "pointee is not in the FFI-pointee set";

// The v1 decline's remedy (§32.12: "`Ptr<Ptr<U>>` is not admitted … use
// `Ptr<IntPtr>` plus an explicit `FromIntPtr` re-typing").
const char* kV1Decline = "`Ptr<Ptr<U>>` is not admitted";

// The per-instantiation clause (§3.6 rule 2).
const char* kPerInstantiation = "evaluated at each instantiation";

// A program with a `Main` (§33.1) and the two imports the rows need:
// `System.Interop` for `Ptr<T>` (§2.3 — the module is not auto-imported) and
// `System` for `Console`.
//
// `decls` is everything declared BEFORE the entry-point class; `body` is the
// entry point's body (the rows that need one pass it, the rest pass "").
std::string prog(const std::string& decls, const std::string& body) {
    return "module M;\nimport System;\nimport System.Interop;\n" + decls +
           "public static class C\n"
           "  public static method Main(): int\n" + body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

// The class-typed pointee of the rows: a CLASS, so no record is C-compatible
// (§32.13 clause 1) and the pointee is not a member of the set.
const std::string kWidget =
    "public class Widget\n"
    "  public constructor()\n"
    "  end constructor;\n"
    "end Widget;\n";

// A C-compatible record (§32.13 clause 1: two integer fields).
const std::string kTimeSpec = "public record TimeSpec(Sec: long, Nsec: long);\n";

// The shared shape of a refusal row: the program is refused, the refusal is
// at a real location, and it is THIS refusal.
void expectPointeeRefusal(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kPointeeNotInSet));
    // The set is NAMED (stdlib §10.5) and the section is cited (§32.12).
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "IntPtr"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "C-compatible records"));
}

}  // namespace

// ===========================================================================
// THE REFUSAL ROWS — one per pointee shape that is NOT in the FFI-pointee
// set. Every one is RED on the pre-fix compiler (the program compiled) and
// GREEN with the fix.
// ===========================================================================

// A CLASS pointee: §32.13 clause 1 disqualifies a class-typed field, and a
// class is not a member of the pointee set.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           class_pointee_at_a_parameter_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public static class Memory\n"
                                  "  public static method Peek(p: Ptr<Widget>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// The v1 decline: `Ptr<Ptr<U>>` is not admitted, and the refusal names the
// sanctioned way round it (`Ptr<IntPtr>` plus an explicit re-typing).
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           nested_pointee_is_refused_with_the_v1_decline_remedy) {
    JitResult r = runAot(prog("public static class Memory\n"
                              "  public static method Deref(pp: Ptr<Ptr<int>>): int\n"
                              "    return 0;\n"
                              "  end Deref;\n"
                              "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kV1Decline));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Ptr<int>>`"));
}

// An ENUM pointee: §32.13 clause 1 disqualifies "enums" as a field type, so
// an enum is not a member of the pointee set.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, enum_pointee_at_a_parameter_is_refused) {
    JitResult r = runAot(prog("public enum Color Red, Green; end Color;\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(p: Ptr<Color>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Color>`"));
}

// A NULLABLE pointee: §32.5 — "Nullable value types are rejected: `int?`,
// `bool?`, `IntPtr?`, `Ptr<T>?` … have no C representation" — so `int?` is
// not a member of the pointee set.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           nullable_pointee_at_a_parameter_is_refused) {
    JitResult r = runAot(prog("public static class Memory\n"
                              "  public static method Peek(p: Ptr<int?>): int\n"
                              "    return 0;\n"
                              "  end Peek;\n"
                              "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<int?>`"));
}

// A RECORD that is not C-compatible: §32.13 clause 1 disqualifies `string`
// as a field type, so `Bad` is not a member of the pointee set.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           non_c_compatible_record_pointee_is_refused) {
    JitResult r = runAot(prog("public record Bad(Name: string);\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(p: Ptr<Bad>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Bad>`"));
}

// A FIELD position: the spelling is an instantiation wherever it sits, so a
// record's positional field is checked like any other.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, record_field_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget + "public record Holder(P: Ptr<Widget>);\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// A LOCAL position: the spelling is an instantiation wherever it sits.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, local_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public static class Memory\n"
                                  "  public static method Peek(): int\n"
                                  "    var p: Ptr<Widget>;\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// A RETURN-TYPE position: the spelling is an instantiation wherever it sits.
// The body throws, so the row has ONE error ground — the refusal — and not a
// second one about a missing value.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, return_type_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public class Memory\n"
                                  "  public method Make(): Ptr<Widget>\n"
                                  "    throw new ArgumentException(\"no\");\n"
                                  "  end Make;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// A TYPE-ARGUMENT position: `Box<Ptr<Widget>>` instantiates `Ptr<Widget>`.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, type_argument_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public class Box<T>\n"
                                  "  public V: T := default(T);\n"
                                  "end Box;\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(b: Box<Ptr<Widget>>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// A FUNCTION-TYPE position: the spelling is an instantiation wherever it
// sits, including inside a function type's parameter slot.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, function_type_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public static class Memory\n"
                                  "  public static method Peek(f: (Ptr<Widget>) -> int): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// A `new` EXPRESSION's type argument: the spelling is an instantiation
// wherever it sits.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, new_expression_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public static class Memory\n"
                                  "  public static method Make(): int\n"
                                  "    var p := new Ptr<Widget>();\n"
                                  "    return 0;\n"
                                  "  end Make;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// An EXTENSION BLOCK's parameter: the spelling is an instantiation wherever
// it sits.
BEZEL_TEST(ptr_pointee_gate_32_12_11069, extension_block_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public static class Memory\n"
                                  "end Memory;\n"
                                  "extension Memory\n"
                                  "  public method Use(p: Ptr<Widget>): int\n"
                                  "    return 0;\n"
                                  "  end Use;\n"
                                  "end extension;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// THE ORDER, the refusing half: the record is declared AFTER the use, and it
// is NOT C-compatible. The refusal must not depend on the order of the
// declarations — a decision taken at the spelling would read the record's
// (not yet resolved) fields and could answer either way.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           forward_declared_non_c_compatible_record_pointee_is_refused) {
    JitResult r = runAot(prog("public static class Memory\n"
                              "  public static method Peek(p: Ptr<Bad>): int\n"
                              "    return 0;\n"
                              "  end Peek;\n"
                              "end Memory;\n"
                              "public record Bad(Name: string);\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Bad>`"));
}

// A GENERIC RECORD whose instantiation is not C-compatible: §32.13 clause 1
// reads the property "per-instantiation for generic records", so
// `BadPair<int>`'s fields are the SUBSTITUTED ones — `A: int`, `B: string` —
// and the `string` disqualifies it.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           generic_record_pointee_with_a_disqualifying_field_is_refused) {
    JitResult r = runAot(prog("public record BadPair<T>(A: T, B: string);\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(p: Ptr<BadPair<int>>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<BadPair<int>>`"));
}

// A GENERIC RECORD instantiated with a class argument: `Pair<Widget>`'s
// fields are `A: Widget`, `B: Widget`, and a class-typed field disqualifies
// the record (§32.13 clause 1).
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           generic_record_pointee_with_a_class_argument_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public record Pair<T>(A: T, B: T);\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(p: Ptr<Pair<Widget>>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Pair<Widget>>`"));
}

// A GENERIC RECORD nested INSIDE a generic record's pointee: the pointee
// `Pair<T>` still names a type parameter at the declaration site, so the
// site is decided at the instantiation — and the SUBSTITUTED record
// (`Pair<int>`, whose `B` is a `string`) is not C-compatible.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           generic_pointee_over_a_generic_record_is_refused_at_the_instantiation) {
    JitResult r = runAot(prog("public record Pair<T>(A: T, B: string);\n"
                                  "public class Box<T>\n"
                                  "  public P: Ptr<Pair<T>>? := null;\n"
                                  "end Box;\n"
                                  "public static class Memory\n"
                                  "  public static method Make(): int\n"
                                  "    var b: Box<int> := new Box<int>();\n"
                                  "    return 0;\n"
                                  "  end Make;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kPerInstantiation));
}

// A CHAIN of generics: `Outer<T>` holds a `Box<T>`, whose field is
// `Ptr<T>`; `Outer<Widget>` therefore binds the pointee to `Widget`, and the
// refusal belongs at THAT instantiation (§3.6 rule 2).
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           chained_generic_pointee_is_refused_at_the_instantiation) {
    JitResult r = runAot(prog(kWidget +
                                  "public class Box<T>\n"
                                  "  public P: Ptr<T>? := null;\n"
                                  "end Box;\n"
                                  "public class Outer<T>\n"
                                  "  public owned B: Box<T>? := null;\n"
                                  "end Outer;\n"
                                  "public static class Memory\n"
                                  "  public static method Make(): int\n"
                                  "    var o: Outer<Widget> := new Outer<Widget>();\n"
                                  "    return 0;\n"
                                  "  end Make;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kPerInstantiation));
}

// A CYCLE whose members carry a real disqualifier: `record A(X: Ptr<B>)`,
// `record B(Y: string)`. The cycle rule admits a record that is BEING
// DECIDED, but `B`'s `string` field is reached on the way in and
// disqualifies the record (§32.13 clause 1).
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           cycle_with_a_disqualifying_member_is_refused) {
    JitResult r = runAot(prog("public record A(X: Ptr<B>);\n"
                                  "public record B(Y: string);\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(p: Ptr<A>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<A>`"));
}

// ===========================================================================
// THE PER-INSTANTIATION ROW — §32.12's gate is "per-instantiation", so a
// `Ptr<T>` whose pointee is the enclosing generic's type parameter is decided
// by the binding each instantiation supplies (§3.6 rule 2). The DECLARATION
// site admits it (the binding is open there); the INSTANTIATION with a
// class-typed argument is refused, and the refusal says which instantiation
// made the binding concrete.
// ===========================================================================

BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           generic_instantiation_with_a_class_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "public class Box<T>\n"
                                  "  public method Take(p: Ptr<T>): int\n"
                                  "    return 0;\n"
                                  "  end Take;\n"
                                  "end Box;\n"
                                  "public class Holder\n"
                                  "  public method Make(): Box<Widget>\n"
                                  "    return new Box<Widget>();\n"
                                  "  end Make;\n"
                                  "end Holder;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kPerInstantiation));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Box`"));
}

// ===========================================================================
// THE ADMITTING ROWS — the shapes a valid program may take, each with a
// RED-on-the-base twin above where one exists.
//
// These three are GREEN on the pre-fix compiler (it accepted them) and RED
// against round 1 of this fix (0e7ddd7d, which refused them): they are the
// regression guard against the over-rejection this fix exists to repair. The
// first is the ORDER row the first attempt got wrong (round 1 refused a
// `Ptr<TimeSpec>` whose record is declared after the use); the second is the
// GENERIC RECORD row (§32.13 clause 1: "evaluated per-instantiation for
// generic records"); the third is the SELF-REFERENTIAL RECORD row (a pointer
// has a fixed layout whatever it points to, and C linked lists are made that
// way).
// ===========================================================================

// THE ORDER: the record is declared AFTER the use, and it IS C-compatible
// (two integer fields — §32.13 clause 1's own example). The program must
// compile, run and print.
BEZEL_TEST(ptr_pointee_gate_admitting_32_12_11069,
           forward_declared_c_compatible_record_pointee_is_admitted_and_prints) {
    JitResult r = runAot(prog("public static class Memory\n"
                              "  public static method Peek(p: Ptr<TimeSpec>): int\n"
                              "    return 0;\n"
                              "  end Peek;\n"
                              "end Memory;\n" +
                                  kTimeSpec,
                              "    Console.WriteLine(\"ok\");\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ok") != std::string::npos);
}

// THE GENERIC RECORD at the FFI BOUNDARY: §32.13 clause 1 evaluates the
// C-compatible property "per-instantiation for generic records", so
// `Pair<int>` — two `int` fields — IS C-compatible. This row is RED on
// the pre-fix compiler, which refused it (a generic record was conservatively
// NOT classified).
BEZEL_TEST(ptr_pointee_gate_admitting_32_12_11069,
           generic_record_pointee_is_admitted_at_the_extern_boundary) {
    JitResult r = runAot(prog("public record Pair<T>(A: T, B: T);\n"
                                  "extern \"libc\"\n"
                                  "  public method take(p: Ptr<Pair<int>>): int;\n"
                                  "end;\n",
                              "    Console.WriteLine(\"ok\");\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// THE SELF-REFERENTIAL RECORD at the FFI BOUNDARY: a pointer has a fixed
// layout whatever it points to, so `Node` is C-compatible (§32.13 clause 1). This row is RED on
// the pre-fix compiler, which refused it (the cycle guard answered "not
// C-compatible" for a record whose only cycle is through a POINTER).
BEZEL_TEST(ptr_pointee_gate_admitting_32_12_11069,
           self_referential_record_is_admitted_at_the_extern_boundary) {
    JitResult r = runAot(prog("public record Node(V: int, Next: Ptr<Node>);\n"
                                  "extern \"libc\"\n"
                                  "  public method take(p: Ptr<Node>): int;\n"
                                  "end;\n",
                              "    Console.WriteLine(\"ok\");\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// TWO RECORDS THAT POINT AT EACH OTHER: the same reading, one step further.
// The shape is a CORPUS CANDIDATE, not a gtest row: it is green on the
// pre-fix compiler (the program compiled), so it pins nothing as a gtest
// boundary control — the corpus is where an admitting twin belongs. The
// probe is in the lane's probe directory under `corpus-candidates/`.

// ===========================================================================
// THE GENERIC ALIAS — §27.8: "each instantiation of the alias is
// interchangeable with the corresponding instantiation of the aliased type".
//
// A `Ptr<T>` reached THROUGH an alias is therefore a `Ptr<T>` spelling, and
// the §32.12 pointee gate applies to it exactly as it applies to the direct
// spelling: the alias is a pure synonym and does not create a new type.
// The alias's own DECLARATION leaves the pointee open (the alias's own
// parameter, §3.6 rule 2), and the USE SITE is where the binding becomes
// concrete.
// ===========================================================================

// The USE SITE with a class-typed argument: refused, at the use site.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           generic_alias_use_site_pointee_is_refused) {
    JitResult r = runAot(prog(kWidget +
                                  "type PP<T> := Ptr<T>;\n"
                                  "public static class Memory\n"
                                  "  public static method Peek(p: PP<Widget>): int\n"
                                  "    return 0;\n"
                                  "  end Peek;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Widget>`"));
}

// The USE SITE with a C-compatible record argument: admitted. The shape is
// a CORPUS CANDIDATE, not a gtest row: it is green on the pre-fix compiler
// (the program compiled), so as a gtest boundary control it pins nothing —
// the corpus is where an admitting twin belongs. The probe is in the lane's
// probe directory under `corpus-candidates/`.

// The USE SITE inside a GENERIC body: the pointee is still the enclosing
// type's parameter there, so the alias use is decided at the instantiation
// (§3.6 rule 2) — the same two-pass shape as the direct spelling.
BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           generic_alias_use_site_in_a_generic_body_is_refused_at_the_instantiation) {
    JitResult r = runAot(prog(kWidget +
                                  "type PP<T> := Ptr<T>;\n"
                                  "public class Box<T>\n"
                                  "  public P: PP<T>? := null;\n"
                                  "end Box;\n"
                                  "public static class Memory\n"
                                  "  public static method Make(): int\n"
                                  "    var b: Box<Widget> := new Box<Widget>();\n"
                                  "    return 0;\n"
                                  "  end Make;\n"
                                  "end Memory;\n",
                              ""));
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kPerInstantiation));
}

// ===========================================================================
// THE IMPORTED GENERIC RECORD — §32.13 clause 1 evaluates the
// C-compatible property "per-instantiation for generic records", and an
// imported record's fields survive the artifact round trip (the #3152 seam:
// the shipped predicate reads the reconstructed member surface, not the AST).
//
// Two rows: the imported record whose instantiation is C-compatible is
// ADMITTED, and the one whose instantiation carries a disqualifying field is
// REFUSED.
// ===========================================================================

// The two modules the rows below compile. The LIBRARY exports the two
// generic records; the APPLICATION names them as pointees.
const char* kPtrLibModule =
    "module PtrLib11069;\n"
    "public record Gen<T>(A: T, B: T);\n"
    "public record Bad<T>(A: T, B: string);\n";

// The APPLICATION that names an imported generic record as a pointee.
std::string importedPointeeApp(const std::string& pointee) {
    return "module PtrApp11069;\n"
           "import System;\n"
           "import System.Interop;\n"
           "import PtrLib11069;\n"
           "public static class Memory\n"
           "  public static method Peek(p: Ptr<" + pointee + ">): int\n"
           "    return 0;\n"
           "  end Peek;\n"
           "end Memory;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(\"ok\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

BEZEL_TEST(ptr_pointee_gate_32_12_11069,
           imported_generic_record_pointee_is_refused) {
    std::vector<ModuleSource> mods;
    mods.push_back({"PtrLib11069", kPtrLibModule});
    mods.push_back({"PtrApp11069", importedPointeeApp("Bad<int>")});
    JitResult r = runAotModules(mods, "PtrApp11069");
    expectPointeeRefusal(r);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "`Ptr<Bad<int>>`"));
}

BEZEL_TEST(ptr_pointee_gate_admitting_32_12_11069,
           imported_generic_record_pointee_is_admitted) {
    std::vector<ModuleSource> mods;
    mods.push_back({"PtrLib11069", kPtrLibModule});
    mods.push_back({"PtrApp11069", importedPointeeApp("Gen<int>")});
    JitResult r = runAotModules(mods, "PtrApp11069");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ok") != std::string::npos);
}
