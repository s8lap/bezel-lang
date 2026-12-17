// Regression tests for #10777 — a `static readonly` field (or static
// auto-property) of type `Object` initialized with a VALUE-typed literal
// ABORTED THE COMPILER with malformed IR.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// spec §8.6 "Boxing" (v0.362) states, verbatim:
//
//   "When a value type is used where `Object` (or an interface implemented by
//    the value type) is expected, the value is **boxed**: a heap-allocated
//    wrapper holds the value. Boxed values are runtime-managed ([§28.9])."
//
// spec §22.12 (v0.362) rule 4 admits a `static readonly` field of CLASS type
// (the declaration-site warning is the programmer's obligation, not a
// rejection), and §22.13 (v0.362) puts a static field's initializer in the
// type's own static initialization: "Within a single type, static fields are
// initialized in textual declaration order."
//
// spec §28.9 (v0.362) lists "Boxed value types" among the runtime-managed
// types — the box's lifetime is the runtime's, so a boxed value in a
// process-global static is never reclaimed and never a leak.
//
// So `static readonly _o: Object := 12345;` is a LEGAL program whose value is
// a §8.6 BOX, created when the type's static initialization runs.
//
// WHAT THE DEFECT WAS.
//
// `declareStatics` (src/codegen/LlvmBackend_Setup.cpp) bakes a `readonly`
// static's initializer into the backing global as the global's LLVM
// initializer, and `constInitForExpr` builds each literal arm AGAINST THE
// SLOT'S TYPE.  For an `Object` slot the slot type is a POINTER, and
// `llvm::ConstantInt::get(<a pointer type>, ...)` is an unchecked
// `cast<IntegerType>` inside LLVM: the module then failed the verifier —
//
//   Global variable initializer type does not match global variable type!
//   ptr @"bz$P.Program$_o"
//   bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// — so the program did not compile at all.  The same held for a `bool` and a
// `double` literal at an `Object` slot, and for the static AUTO-PROPERTY
// spelling of the same declaration.
//
// The generic-instantiation path already had the guard this path lacked
// (`constInitShapeFits` + the folded constant's own type — #2899's "a
// caller's `getType() == ty` comparison"), and the sibling RUNTIME paths
// (instance field initializer, local declaration, assignment, call argument,
// return) already applied §8.6's `boxForTarget`.
//
// THE FIX.
//
// A literal folds into a static slot only when the folded constant IS the
// slot's own type: a value-typed literal at an `Object` / interface slot is
// §8.6's BOXING — a runtime heap allocation, not a compile-time constant — so
// it is stored at RUNTIME by the synthesized static initializer, boxed per
// §8.6, exactly like any other non-constant initializer.
//
// Every row below asserts the OUTPUT: the program COMPILES, RUNS, and PRINTS
// the value §8.6's boxing preserves.  On the base the program does not even
// compile — the compiler aborts with malformed IR — so a row that asserted
// only "it compiles" would be vacuous.
//
// The base-green admitting twins (a `readonly` static of an `int` / `string` /
// class type, a mutable static, a `static readonly` of `Object` holding a
// STRING — a reference source, which is NOT boxed) are in the lane's
// `corpus-candidates/` directory, because a program that is green on both
// arms is not a gtest row (lane contract §7).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

using bezel::test::diagnosticMessageContains;

namespace {

// The program's stdout with ONE trailing line-ending stripped (the same rule
// the other AOT rows apply), so the expectation is platform-independent.
std::string oneLine(const std::string& out) {
    std::string s = out;
    if (!s.empty() && s.back() == '\n') {
        s.pop_back();
        if (!s.empty() && s.back() == '\r') s.pop_back();
    }
    return s;
}

std::vector<std::string> lines(const std::string& out) {
    std::vector<std::string> ls;
    std::string cur;
    for (char c : out) {
        if (c == '\n') {
            if (!cur.empty() && cur.back() == '\r') cur.pop_back();
            ls.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) {
        if (cur.back() == '\r') cur.pop_back();
        ls.push_back(cur);
    }
    return ls;
}

// The issue's own shape: a `static readonly` FIELD of type `Object` holding a
// boxed `int`.
const char* kFieldInt =
    "module M; "
    "public class Program "
    "  private static readonly _o: Object := 12345; "
    "  public static method Main(): int "
    "    Console.WriteLine(Program._o.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The same shape spelled as a static AUTO-PROPERTY (§23.1) — the sibling
// declaration form of the same member kind.
const char* kPropInt =
    "module M; "
    "public class Program "
    "  private static readonly property _o: Object := 12345; "
    "  public static method Main(): int "
    "    Console.WriteLine(Program._o.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The NULLABLE form of the same slot (§7.1: a nullable reference is still a
// pointer, so the slot type is the same `ptr`).
const char* kFieldNullableInt =
    "module M; "
    "public class Program "
    "  private static readonly _o: Object? := 12345; "
    "  public static method Main(): int "
    "    var x := Program._o; "
    "    if x <> null then "
    "      Console.WriteLine(x!.ToString()); "
    "    end; "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A `double` literal at an `Object` slot — the second literal shape whose
// folded constant (a `double`) is not the slot's own type.
const char* kFieldDouble =
    "module M; "
    "public class Program "
    "  private static readonly _o: Object := 1.5; "
    "  public static method Main(): int "
    "    Console.WriteLine(Program._o.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A `bool` literal at an `Object` slot.  §8.5 (v0.362): "A boxed receiver's
// rendering borrows the box's payload for the call, exactly as an unboxed
// receiver's borrows the value" — so the BOXED rendering is the VALUE's
// rendering, and the row compares the two rather than hard-coding the
// spelling.
const char* kFieldBool =
    "module M; "
    "public class Program "
    "  private static readonly _o: Object := true; "
    "  public static method Main(): int "
    "    var v: bool := true; "
    "    Console.WriteLine(v.ToString()); "
    "    Console.WriteLine(Program._o.ToString()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The common shape of rows 1-4: the program must compile, run, print exactly
// `expected`, and exit 0.
//
// NOTE: there is deliberately NO `if (!r.ran) return;` guard here.  Such a
// guard is an ABSORBING site — it turns a toolchain failure into a pass — and
// `scripts/check_toolchain_skip_surface.py`'s `absorbing_sites` ratchet may
// only fall (CLAUDE.md, *Vacuous-oracle traps*).  The `BEZEL_EXPECT_TRUE(r.ran)`
// inside the helper already records the failure, and the stdout comparison
// fails too.
void expectPrints(const char* prog, const std::string& expected) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(oneLine(r.stdoutText), expected);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE — a `static readonly` FIELD of type `Object`.
// ===========================================================================

// §8.6 / §22.12 / §22.13 / #10777: `static readonly _o: Object := 12345;`
// must compile, box the `int` when the type's static initialization runs, and
// read back as "12345".
//
// On the base this ABORTED THE COMPILER ("Global variable initializer type
// does not match global variable type! / IR verification failed"), so the
// program printed nothing at all.
BEZEL_TEST(codegen_static_readonly_object_box_10777,
           field_int_literal_at_object_slot_prints_12345_spec_8_6) {
    expectPrints(kFieldInt, "12345");
}

// ===========================================================================
// The AUTO-PROPERTY sibling (§23.1) — the same member kind, same shape.
// ===========================================================================

// §8.6 / §22.13 / §23.1 / #10777: the static auto-property spelling of the
// same declaration must box the same way.  On the base it aborted the
// compiler with the same verifier error.
BEZEL_TEST(codegen_static_readonly_object_box_10777,
           auto_property_int_literal_at_object_slot_prints_12345_spec_8_6) {
    expectPrints(kPropInt, "12345");
}

// ===========================================================================
// The NULLABLE slot (§7.1) — a nullable reference is still a pointer.
// ===========================================================================

// §7.1 / §8.6 / §22.13 / #10777: `Object?` is a nullable REFERENCE, so the
// slot is the same pointer and the same boxing applies.  On the base the
// compiler aborted with the same verifier error.
BEZEL_TEST(codegen_static_readonly_object_box_10777,
           nullable_object_slot_int_literal_prints_12345_spec_7_1) {
    expectPrints(kFieldNullableInt, "12345");
}

// ===========================================================================
// The other VALUE shape — a `double` literal.
// ===========================================================================

// §8.6 / §22.13 / #10777: the second literal shape whose folded constant is
// not the slot's own type.  On the base the compiler aborted with the same
// verifier error.
BEZEL_TEST(codegen_static_readonly_object_box_10777,
           field_double_literal_at_object_slot_prints_1_5_spec_8_6) {
    expectPrints(kFieldDouble, "1.5");
}

// ===========================================================================
// The `bool` literal — §8.5's boxed rendering is the value's rendering.
// ===========================================================================

// §8.5 / §8.6 / §22.13 / #10777: a boxed receiver's rendering borrows the
// box's payload for the call, exactly as an unboxed receiver's borrows the
// value — so the two renderings agree.  The row compares them rather than
// hard-coding the spelling, and asserts the rendering is not empty (so an
// empty-vs-empty pair cannot pass vacuously).
BEZEL_TEST(codegen_static_readonly_object_box_10777,
           bool_literal_at_object_slot_renders_the_value_spec_8_5) {
    JitResult r = runAot(kFieldBool);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::vector<std::string> ls = lines(r.stdoutText);
    BEZEL_EXPECT_EQ(ls.size(), static_cast<std::size_t>(2));
    if (ls.size() == 2) {
        BEZEL_EXPECT_FALSE(ls[0].empty());
        BEZEL_EXPECT_EQ(ls[1], ls[0]);
    }
}
