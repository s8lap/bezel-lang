// Regression rows for #10619 — an `Object`-typed ARGUMENT did not reach the
// `Object` SLOT's `Equals` when the slot's member is spelled at the OWN type.
//
// §8.3 (v0.362): the slot's member "is one candidate, applicable at every
// argument"; "Through the slot an argument that is not a `C`, `null` included,
// compares unequal without the body running, so a `C?`- or `Object?`-typed
// argument reaches the member the same way". §9.2 says the same of a value
// kind; §12.2: "An `Equals` at the class's own type, `C` or `C?`, is not an
// overload but the `Object` slot's second spelling"; stdlib §2.9
// (`IEquatable<T>`): the member is "reached ... through an `Object`-typed
// receiver or argument, where a non-`T` or `null` argument compares unequal".
//
// So the call `c.Equals(o)` at `o: Object` binds to the ONE virtual member
// that fills the `Object` slot, and the answer is "unequal" unless the
// argument really is a `C` — the member's body runs only then.
//
// The three spellings the issue names are covered here: a CLASS's own-typed
// `Equals(other: C)` (the issue's verbatim repro), a RECORD that DECLARES its
// own `Equals(other: R)`, and an INTERFACE-typed receiver (`e: IEquatable<R>`).
// The extra shapes the lane brief asks for are covered too: a record with NO
// declared `Equals` (the generated slot member), a GENERIC class, and the
// same two spellings across a MODULE BOUNDARY.
//
// Every row runs 200 iterations on the CHECKED oracle (generated-code ASan +
// LeakSanitizer), so a box that the new path leaks is a leak report, not a
// silent growth. Every row asserts the program's stdout AND its exit code.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The issue's repro, verbatim, with the loop the lane brief asks for (200
// iterations, so a per-call leak is 200 allocations / 4800 bytes).
const char* kIssueRepro =
    "module M;\n"
    "class C: IEquatable<C>\n"
    "  public constructor() end constructor;\n"
    "  public method Equals(other: C): bool return true; end Equals;\n"
    "  public override method GetHashCode(): int return 7; end GetHashCode;\n"
    "end C;\n"
    "class App\n"
    "  public static method Main(): int\n"
    "    var hits := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var c := new C();\n"
    "      var o: Object := new C();\n"
    "      if c.Equals(o) then hits := hits + 1; end if;\n"
    "    end for;\n"
    "    Console.WriteLine(hits.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end App;\n";

// fix-forward round 2 of #10619 (the review rev-m61c's REJECT): a member
// whose RETURN TYPE is not the slot's `bool` is not the slot's member, so
// the `Object`-typed argument keeps its §5.1 check — the base's answer, and
// the answer the fix-forward restores (before it, the compiler SIGSEGVed on
// this program).
//
// §8.1: the slot's member is `public virtual method Equals(other: Object?):
// bool;`. §8.3: the own-typed `Equals` and `override Equals(other: Object?)`
// "are two spellings of ONE virtual member" — so the own-typed spelling
// carries the slot's `bool` return too; §12.1: "Visibility, return type,
// parameter types, and parameter modifiers must match the base member
// exactly". A member at a NULLABLE return (`bool?`) is a different
// signature: it fills no slot, so §8.3's slot rule ("the member is one
// candidate, applicable at every argument") does not reach it.
//
// The CLASS shape (the review's p20 probe).
const char* kNullableReturnClassProbe =
    "module M;\n"
    "class C\n"
    "  public constructor(x: int) X := x; end constructor;\n"
    "  public property X: int;\n"
    "  public method Equals(other: C): bool? return X = other.X; end Equals;\n"
    "  public override method GetHashCode(): int return X; end GetHashCode;\n"
    "end C;\n"
    "class Program\n"
    "  public static method Main(): int\n"
    "    var a := new C(3);\n"
    "    var o: Object := new C(3);\n"
    "    Console.WriteLine((a.Equals(o) ?? false).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The RECORD shape (the review's p18 probe): the same member on a value
// kind, whose own-typed `Equals` is declared `override`.
const char* kNullableReturnRecordProbe =
    "module M;\n"
    "record P(x: int)\n"
    "  public override method Equals(other: P): bool? => x = other.x;\n"
    "  public override method GetHashCode(): int => x;\n"
    "end P;\n"
    "class Program\n"
    "  public static method Main(): int\n"
    "    var a := new P(3);\n"
    "    var o: Object := new P(3);\n"
    "    Console.WriteLine((a.Equals(o) ?? false).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The generic-METHOD shape (the review's p15 probe): a generic method's
// body calls the slot's `Equals` with a bare TYPE-PARAMETER argument. The
// generic method's parameters are ERASED to placeholders, so the argument
// carries no runtime type for §8.3's slot test to read, and the member's
// own-typed parameter (the class, a pointer) cannot take it either — the
// compiler used to hand it a non-pointer and abort in the IR verifier
// ("IR verification failed (malformed IR emitted)").
const char* kTypeParameterSlotProbe =
    "module M;\n"
    "class C: IEquatable<C>\n"
    "  public constructor(x: int) X := x; end constructor;\n"
    "  public property X: int;\n"
    "  public method Equals(other: C): bool return X = other.X; end Equals;\n"
    "  public override method GetHashCode(): int return X; end GetHashCode;\n"
    "end C;\n"
    "class App\n"
    "  public static method Main(): int\n"
    "    var c := new C(1);\n"
    "    Console.WriteLine(Eq(c, 1).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "  public static method Eq<T>(c: C, o: T): bool => c.Equals(o);\n"
    "end App;\n";

// The fix's ADMISSION, one call, no loop: the same shape with a `bool`-
// returning member — the slot's member — whose `Object`-typed argument
// reaches it (§8.3). Every row below runs it beside the refusal it pins,
// so that the row is RED on the base (where the admission is refused) and
// GREEN only where the pair holds: the slot's member admits, the non-slot's
// member does not.
const char* kSlotAdmissionProbe =
    "module M;\n"
    "class C: IEquatable<C>\n"
    "  public constructor() end constructor;\n"
    "  public method Equals(other: C): bool return true; end Equals;\n"
    "  public override method GetHashCode(): int return 7; end GetHashCode;\n"
    "end C;\n"
    "class App\n"
    "  public static method Main(): int\n"
    "    var c := new C();\n"
    "    var o: Object := new C();\n"
    "    Console.WriteLine(c.Equals(o).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end App;\n";

// The program was REFUSED at compile time — not crashed, not timed out, not
// an ASan report — and the diagnostic names the §5.1 rule (the base's
// diagnostic for these programs).
void refusedAtCompileTimeWithRule(const JitResult& r, const char* rule) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, rule));
}

}  // namespace

// #10619's own repro: the class's own-typed `Equals(other: C)` reached
// through the `Object` slot with an `Object`-typed argument. The argument
// holds a `C`, so the member's body runs and answers TRUE — 200 times.
//
// RED on the base (r30-c1): the call is REFUSED — "the argument `other` to
// call to `Equals` has a type that is not implicitly convertible to the target
// type (§5.1)".
BEZEL_TEST(object_slot_equals_object_argument_10619,
           class_own_typed_equals_object_argument_reaches_the_slot) {
    JitResult r = runAotChecked(kIssueRepro);
    expectClean(r, 0, std::string("200\n"));
}

// §8.3's slot rule: "Through the slot an argument that is not a `C`, `null`
// included, compares unequal WITHOUT the body running". The member here
// answers TRUE for every argument, so every answer below is the SLOT's rule
// and not the member's.
BEZEL_TEST(object_slot_equals_object_argument_10619,
           class_own_typed_equals_foreign_argument_is_unequal) {
    JitResult r = runAotChecked(R"(
module M;
class C: IEquatable<C>
  public constructor() end constructor;
  public method Equals(other: C): bool return true; end Equals;
  public override method GetHashCode(): int return 7; end GetHashCode;
end C;
class Other
  public constructor() end constructor;
end Other;
class App
  public static method Main(): int
    var c := new C();
    var same: Object := new C();
    var other: Object := new Other();
    var text: Object := "hello";
    var number: Object := 5;
    var nothing: Object := null;
    var hits := 0;
    for var i in 0..<200 do
      if c.Equals(same) then hits := hits + 1; end if;
      if not c.Equals(other) then hits := hits + 1; end if;
      if not c.Equals(text) then hits := hits + 1; end if;
      if not c.Equals(number) then hits := hits + 1; end if;
      if not c.Equals(nothing) then hits := hits + 1; end if;
    end for;
    Console.WriteLine(hits.ToString());
    return 0;
  end Main;
end App;
)");
    expectClean(r, 0, std::string("1000\n"));
}

// §9.2: "a declared own-typed `Equals`, the record's one `Equals` and its
// `Object` slot, answers every `.Equals` call, directly at a `T`-typed
// argument and through the slot at any other". The record's declared member
// READS its argument (the payload's X), so an answer of TRUE means the
// member's body really ran on the box's payload.
BEZEL_TEST(object_slot_equals_object_argument_10619,
           record_declared_own_typed_equals_object_argument_reaches_the_slot) {
    JitResult r = runAotChecked(R"(
module M;
record Pt(X: int, Y: int): IEquatable<Pt>
  public method Equals(other: Pt): bool return X = other.X; end Equals;
  public method GetHashCode(): int return X; end GetHashCode;
end Pt;
class App
  public static method Main(): int
    var hits := 0;
    for var i in 0..<200 do
      var p := new Pt(1, 2);
      var o: Object := new Pt(1, 2);
      var o2: Object := new Pt(9, 3);
      if p.Equals(o) then hits := hits + 1; end if;
      if not p.Equals(o2) then hits := hits + 1; end if;
    end for;
    Console.WriteLine(hits.ToString());
    return 0;
  end Main;
end App;
)");
    expectClean(r, 0, std::string("400\n"));
}

// The same record shape through an INTERFACE-typed receiver — §8.3's "an
// `Object`- or interface-typed receiver" path to the one member (stdlib
// §2.9: the member is "reached ... through an `Object`-typed receiver or
// argument").
BEZEL_TEST(object_slot_equals_object_argument_10619,
           interface_receiver_equals_object_argument_reaches_the_slot) {
    JitResult r = runAotChecked(R"(
module M;
record Pt(X: int, Y: int): IEquatable<Pt>
  public method Equals(other: Pt): bool return X = other.X; end Equals;
  public method GetHashCode(): int return X; end GetHashCode;
end Pt;
class App
  public static method Main(): int
    var hits := 0;
    for var i in 0..<200 do
      var p := new Pt(1, 2);
      var o: Object := new Pt(1, 2);
      var o2: Object := new Pt(9, 3);
      var e: IEquatable<Pt> := p;
      if e.Equals(o) then hits := hits + 1; end if;
      if not e.Equals(o2) then hits := hits + 1; end if;
    end for;
    Console.WriteLine(hits.ToString());
    return 0;
  end Main;
end App;
)");
    expectClean(r, 0, std::string("400\n"));
}

// The struct-like record with NO declared `Equals`: the GENERATED slot member
// (§9.2) answers the `Object`-typed argument structurally. Unchanged
// behaviour, pinned here so the fix cannot have moved it.
BEZEL_TEST(object_slot_equals_object_argument_10619,
           record_without_declared_equals_keeps_structural_answer) {
    JitResult r = runAotChecked(R"(
module M;
record Pt(X: int, Y: int);
class App
  public static method Main(): int
    var hits := 0;
    for var i in 0..<200 do
      var p := new Pt(1, 2);
      var o: Object := new Pt(1, 2);
      var o2: Object := new Pt(9, 3);
      if p.Equals(o) then hits := hits + 1; end if;
      if not p.Equals(o2) then hits := hits + 1; end if;
    end for;
    Console.WriteLine(hits.ToString());
    return 0;
  end Main;
end App;
)");
    expectClean(r, 0, std::string("400\n"));
}

// A GENERIC class's own-typed `Equals(other: Box<T>)`: the runtime identity
// of a `Box<int>` is the PER-MONOMORPHIZATION descriptor (§19.6 / #1843), so
// the slot's type test is made against the instantiation's descriptor.
BEZEL_TEST(object_slot_equals_object_argument_10619,
           generic_class_own_typed_equals_object_argument_reaches_the_slot) {
    JitResult r = runAotChecked(R"(
module M;
class Box<T>
  public constructor(v: T) V := v; end constructor;
  public property V: T;
  public method Equals(other: Box<T>): bool return V = other.V; end Equals;
  public override method GetHashCode(): int return 7; end GetHashCode;
end Box;
class App
  public static method Main(): int
    var hits := 0;
    for var i in 0..<200 do
      var b := new Box<int>(1);
      var o: Object := new Box<int>(1);
      var o2: Object := new Box<int>(2);
      if b.Equals(o) then hits := hits + 1; end if;
      if not b.Equals(o2) then hits := hits + 1; end if;
    end for;
    Console.WriteLine(hits.ToString());
    return 0;
  end Main;
end App;
)");
    expectClean(r, 0, std::string("400\n"));
}

// The two spellings across a MODULE BOUNDARY: the exporting module declares
// the class's / record's own-typed `Equals`, the importing module calls it
// with an `Object`-typed argument (§2.6's cross-module twin of a local rule).
BEZEL_TEST(object_slot_equals_object_argument_10619,
           cross_module_own_typed_equals_object_argument_reaches_the_slot) {
    std::vector<ModuleSource> mods;
    mods.push_back(ModuleSource{
        "Lib",
        "module Lib;\n"
        "public class C: IEquatable<C>\n"
        "  public constructor() end constructor;\n"
        "  public method Equals(other: C): bool return true; end Equals;\n"
        "  public override method GetHashCode(): int return 7; end GetHashCode;\n"
        "end C;\n"
        "public record Pt(X: int, Y: int): IEquatable<Pt>\n"
        "  public method Equals(other: Pt): bool return X = other.X; end Equals;\n"
        "  public method GetHashCode(): int return X; end GetHashCode;\n"
        "end Pt;\n"});
    mods.push_back(ModuleSource{
        "App",
        "module App;\n"
        "import Lib;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    var hits := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var c := new C();\n"
        "      var o: Object := new C();\n"
        "      var p := new Pt(1, 2);\n"
        "      var po: Object := new Pt(1, 2);\n"
        "      var po2: Object := new Pt(9, 3);\n"
        "      if c.Equals(o) then hits := hits + 1; end if;\n"
        "      if p.Equals(po) then hits := hits + 1; end if;\n"
        "      if not p.Equals(po2) then hits := hits + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(hits.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"});
    JitResult r = runAotModulesChecked(mods, "App");
    expectClean(r, 0, std::string("600\n"));
}

// fix-forward round 2 of #10619 (the review rev-m61c's REJECT): the CLASS's
// own-typed `Equals` at a NULLABLE return (`bool?`) is not the SLOT's
// member — §8.1 gives the slot's member the return type `bool`, §8.3 makes
// the own-typed `Equals` and `override Equals(other: Object?)` two spellings
// of ONE virtual member, and §12.1 requires "return type ... to match the
// base member exactly" — so the `Object`-typed argument keeps its §5.1
// check and the program is REFUSED with the base's diagnostic.
//
// Before this fix the compiler SIGSEGVed on this program (the slot's
// uniform dispatch has no `bool?` answer, and the coalesce that read the
// call's value faulted): the refusal is the fix, and the row below pins it.
//
// The row also runs the fix's ADMISSION (the same shape with a `bool`-
// returning member, the slot's member), so the row is RED on the base —
// where the admission is refused — and GREEN only where the pair holds.
BEZEL_TEST(object_slot_equals_object_argument_10619,
           class_nullable_return_equals_object_argument_is_refused) {
    JitResult refused = runAotChecked(kNullableReturnClassProbe);
    refusedAtCompileTimeWithRule(refused, "§5.1");
    // The refusal, not a compiler crash: the SIGSEGV the fix-forward
    // removed reported itself as a crash, not as a diagnostic.
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(refused, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(refused, "terminated by signal"));

    JitResult admitted = runAotChecked(kSlotAdmissionProbe);
    expectClean(admitted, 0, std::string("True\n"));
}

// The RECORD twin of the row above: a value kind's own-typed `Equals` at a
// nullable return is not the slot's member either (§9.2: the value kind's
// own-typed `Equals` "is the one member that fills the kind's `Object`
// slot" — at the slot's `bool` return).
BEZEL_TEST(object_slot_equals_object_argument_10619,
           record_nullable_return_equals_object_argument_is_refused) {
    JitResult refused = runAotChecked(kNullableReturnRecordProbe);
    refusedAtCompileTimeWithRule(refused, "§5.1");
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(refused, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(refused, "terminated by signal"));

    JitResult admitted = runAotChecked(kSlotAdmissionProbe);
    expectClean(admitted, 0, std::string("True\n"));
}

// The generic-METHOD shape: a bare TYPE-PARAMETER argument at the slot's
// `Equals`. A generic method's parameters are ERASED to placeholders, so
// the argument carries no runtime type for §8.3's slot test ("an argument
// that is not a `C` ... compares unequal without the body running") to read,
// and the member's own-typed parameter — the class, a pointer — cannot take
// it either. The compiler used to hand the callee a non-pointer and abort
// in the IR verifier ("IR verification failed (malformed IR emitted)"); it
// now refuses the program with a diagnostic that names the cause, in the
// same class as the base's refusal of this shape (issue #605's permissive
// acceptance).
BEZEL_TEST(object_slot_equals_object_argument_10619,
           generic_method_type_parameter_argument_at_the_slot_is_refused) {
    JitResult refused = runAotChecked(kTypeParameterSlotProbe);
    refusedAtCompileTimeWithRule(refused, "cannot be lowered");
    // The malformed IR is gone: the verifier abort is not the answer any
    // more.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        refused, "IR verification failed"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(refused, "compiler CRASHED"));

    JitResult admitted = runAotChecked(kSlotAdmissionProbe);
    expectClean(admitted, 0, std::string("True\n"));
}

// fix-forward #10619 (review rev-r48-o-10619, F1): a receiver whose static type
// DERIVES from a GENERIC declaring class. `Sub<T>: Box<T>` and
// `IntBox: Box<int>` inherit `Box<T>`'s own-typed `Equals(other: Box<T>)`,
// the slot's member (§8.3). An argument that IS a `Box<int>` (a `Sub<int>`, an
// `IntBox`, statically or behind `Object`) runs the member's body, which
// reads `V`. An argument that is not one (a `Sub<string>`, a `Box<string>`)
// compares unequal without the body running.
//
// On 1c6a6c1a7 the slot's runtime test used the SHARED generic descriptor for
// a derived receiver, and no instantiation's chain contains that descriptor, so
// `sb.Equals(sb2)` printed False (True on the base) and `sb.Equals(o)` False.
BEZEL_TEST(object_slot_equals_object_argument_10619,
           generic_base_derived_receiver_runs_the_member_body) {
    JitResult r = runAotChecked(R"(
module M;
class Box<T>: IEquatable<Box<T>>
  public property V: int;
  public constructor(v: int) V := v; end constructor;
  public method Equals(other: Box<T>): bool return V = other.V; end Equals;
  public override method GetHashCode(): int return V; end GetHashCode;
end Box;
class Sub<T>: Box<T>
  public constructor(v: int) base(v); end constructor;
end Sub;
class IntBox: Box<int>
  public constructor(v: int) base(v); end constructor;
end IntBox;
class App
  public static method Main(): int
    var sb := new Sub<int>(3);
    var sb2 := new Sub<int>(3);
    var b := new Box<int>(3);
    var o: Object := new Sub<int>(3);
    var ss := new Sub<string>(3);
    var ss2 := new Sub<string>(3);
    var os: Object := new Sub<string>(3);
    var ib := new IntBox(3);
    var ib2 := new IntBox(3);
    var oib: Object := new IntBox(3);
    var bs := new Box<string>(3);
    Console.WriteLine(sb.Equals(sb2));
    Console.WriteLine(sb.Equals(b));
    Console.WriteLine(sb.Equals(o));
    Console.WriteLine(ss.Equals(ss2));
    Console.WriteLine(ss.Equals(os));
    Console.WriteLine(sb.Equals(os));
    Console.WriteLine(ib.Equals(ib2));
    Console.WriteLine(ib.Equals(oib));
    Console.WriteLine(ib.Equals(o));
    Console.WriteLine(b.Equals(bs));
    var hits := 0;
    for var i in 0..<200 do
      if sb.Equals(sb2) then hits := hits + 1; end if;
      if sb.Equals(o) then hits := hits + 1; end if;
      if ss.Equals(os) then hits := hits + 1; end if;
      if ib.Equals(oib) then hits := hits + 1; end if;
      if not sb.Equals(os) then hits := hits + 1; end if;
    end for;
    Console.WriteLine(hits.ToString());
    return 0;
  end Main;
end App;
)");
    expectClean(r, 0,
                std::string("True\nTrue\nTrue\nTrue\nTrue\nFalse\nTrue\nTrue\n"
                            "True\nFalse\n1000\n"));
}
