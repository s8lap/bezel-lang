// An IMPORTED generic record whose positional component is ANOTHER generic
// record at the type parameter's own position — issue #10489.
//
// §14.1 (v0.361), *Generic declarations*: "An **instantiation** of a generic
// declaration is the constructed type or constructed member obtained by
// substituting type arguments for its type parameters." §9.1 (v0.361),
// *Records*: a record's positional fields ARE its primary constructor — one
// argument per field, in declaration order. §5.1 (v0.361), *Implicit
// conversions*: the argument's type and the parameter's type are the SAME type
// here, so §5.1 has nothing to convert.
//
// THE DEFECT. The importer materialised the imported record's positional
// field's declared type (`Bx<T>`) from the dependency's metadata, and the
// §5.1 per-slot check compared the call site's argument against it WITHOUT
// substituting this instantiation's type argument for the type parameter —
// so `Bx<int>` (the argument) was compared with `Bx<T>` (the unsubstituted
// field type) and the call was rejected.
//
// MEASURED on the base (`r30-c1` @ a8828fafb — the commit this branch sits
// on), with a real two-module build (`bezelc -c lib.bzl -o lib.o` then
// `bezelc --link=system --import lib.o app.bzl`):
//
//   app.bzl:6:26: the argument `b` to `new Rw` has a type that is not
//   implicitly convertible to the target type (§5.1)
//
// while the ONE-MODULE twin of the same two declarations compiled and ran.
//
// THE FIX. The §5.1 per-slot check substitutes the instantiation's type
// arguments for the type's own parameters before the comparison, through the
// SAME engine the imported generic CLASS's constructor parameters already use
// (`substituteReturnType`, reached through `substituteMemberType`) — which
// substitutes a type parameter nested in another type's type ARGUMENT
// (`Bx<T>` -> `Bx<int>`) and resolves an IMPORTED parameter reference (a
// declaration-less Named with no AST, carrying the parameter's name on
// `importedName`).
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from
// the modules' own `import` declarations.
//
// ⚠ EVERY ROW BELOW IS RED ON THE BASE. The controls that a spec sentence
// decides (the one-module twin, the concrete-component shape, the nested
// shape, the wrong-typed-argument reject) are green on the base and travel as
// conformance-corpus candidates (lane contract §7), not as gtest rows.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The dependency. `Bx10489<T>` is a generic RECORD whose own positional
// field is the bare parameter `T` (the §14.1 / #428-phase-B shape an imported
// generic record has always carried); `Rw10489<T>` is a generic record whose
// positional component is ANOTHER generic record at the SAME parameter —
// `Bx10489<T>` — which is the shape of the defect. `Gb10489<T>` is the
// generic CLASS twin: its primary-constructor parameter carries the same
// nested generic reference, and it is constructed through the same helper.
//
// Every type carries an INSTANCE method and no static field, so no static
// initializer is involved (the #428 family: an imported GENERIC type's static
// initializer never runs across the boundary, and a row whose twins carry
// static fields would measure that separate defect instead of this one).
const char* kLib10489 =
    "module Lib10489; "
    "public record Bx10489<T>(v: T); "
    "public record Rw10489<T>(b: Bx10489<T>) "
    "  public method Get(): int "
    "    return 7; "
    "  end Get; "
    "end Rw10489; "
    // The generic CLASS twin. Its primary-constructor parameter is a
    // CAPTURED field, not a public property (§22.10: a class's primary-
    // constructor parameters are not auto-promoted to public properties, and
    // the importer cannot monomorphize an imported generic type's property
    // accessors yet — #2884), so the stored component is read back through a
    // METHOD whose return type is the class's own parameter `T` — substituted
    // at the call site to the instantiation's argument (§14.1).
    "public class Gb10489<T>(f: Bx10489<T>) "
    "  public method Get(): int "
    "    return 11; "
    "  end Get; "
    "  public method Val(): T "
    "    return f.v; "
    "  end Val; "
    "end Gb10489; ";

// The consumer. It constructs the imported generic record at TWO type
// arguments — `int` and `string` — and reads the stored component back
// (`r.b.v`), so the row pins the VALUE and not merely that the call was
// admitted: an unsubstituted `T` laid out at the `i32` placeholder would
// truncate the string's pointer.
//
// 200 iterations: the leak oracle (LeakSanitizer) needs the repetition to
// see an allocation that a single run would hide.
const char* kApp10489 =
    "module App10489; "
    "import Lib10489; "
    "public class Q10489 "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var i in 0..<200 do "
    "      var bi: Bx10489<int> := new Bx10489<int>(5); "
    "      var ri := new Rw10489<int>(bi); "
    "      total := total + ri.Get() + ri.b.v; "
    "      var bs: Bx10489<string> := new Bx10489<string>(\"hi\"); "
    "      var rs := new Rw10489<string>(bs); "
    "      total := total + rs.Get() + rs.b.v.Length; "
    "    end for; "
    "    Console.WriteLine(total.ToString()); "
    "    return total - 4200; "
    "  end Main; "
    "end Q10489; ";

// The consumer of the generic CLASS twin: 200 iterations of the same
// construction, reading the stored component back.
const char* kAppGb10489 =
    "module AppGb10489; "
    "import Lib10489; "
    "public class QGb10489 "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var i in 0..<200 do "
    "      var b: Bx10489<int> := new Bx10489<int>(5); "
    "      var g := new Gb10489<int>(b); "
    "      total := total + g.Get() + g.Val(); "
    "    end for; "
    "    Console.WriteLine(total.ToString()); "
    "    return total - 3200; "
    "  end Main; "
    "end QGb10489; ";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10489(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash10489(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10489(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10489(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10489(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

void expectClean10489(const JitResult& r, int exitCode,
                       const std::string& out) {
    didNotCrash10489(r, exitCode, out);
    assertNoLeak10489(r);
}

}  // namespace

// §14.1 / §9.1 / §5.1: the imported generic record `Rw10489<T>(b:
// Bx10489<T>)` is constructed at `Rw10489<int>` and at `Rw10489<string>`.
//
// BEFORE the fix: the importer compared the argument's type (`Bx10489<int>`)
// with the UNSUBSTITUTED field type (`Bx10489<T>`) and REJECTED the call —
// "the argument `b` to `new Rw10489` has a type that is not implicitly
// convertible to the target type (§5.1)" — while the one-module twin
// compiled and ran.
//
// AFTER the fix: the field's type at this instantiation IS `Bx10489<int>` /
// `Bx10489<string>` (§14.1), §5.1 has nothing to convert, the program runs,
// and the stored component reads back as the value it was given: 200 × (7 + 5
// + 7 + 2) = 4200, exit 0.
BEZEL_TEST(xmod_imported_generic_record_generic_component_10489,
           imported_generic_record_with_generic_component_constructs_spec_14_1) {
    JitResult r = runAotModules({ModuleSource{"Lib10489", kLib10489},
                                  ModuleSource{"App10489", kApp10489}},
                                 "App10489");
    expectClean10489(r, 0, std::string("4200\n"));
}

// §14.1 / §22.10 / §5.1: the same shape on a generic CLASS's primary
// constructor — the imported `Gb10489<T>(f: Bx10489<T>)`.
//
// BEFORE the fix: the same rejection ("the argument `f` to `new Gb10489` has
// a type that is not implicitly convertible to the target type (§5.1)"). The
// ONE-MODULE twin of this shape was rejected the same way, so the fix closes
// the LOCAL hole as well as the imported one — the two share the §5.1
// per-slot helper.
//
// AFTER the fix: 200 × (11 + 5) = 3200, exit 0.
BEZEL_TEST(xmod_imported_generic_record_generic_component_10489,
           imported_generic_class_with_generic_component_constructs_spec_14_1) {
    JitResult r = runAotModules({ModuleSource{"Lib10489", kLib10489},
                                  ModuleSource{"AppGb10489", kAppGb10489}},
                                 "AppGb10489");
    expectClean10489(r, 0, std::string("3200\n"));
}

// §14.1 / §22.10 / §5.1: the ONE-MODULE twin of the row above — the same
// generic CLASS and the same primary-constructor parameter, declared and
// constructed in ONE module.
//
// This shape was rejected on the base too, by the SAME §5.1 comparison: the
// per-slot check is shared by the local and the imported path, so the local
// twin was the DIFFERENTIAL CONTROL that located the defect in the check
// rather than in the import. It is the row that proves the fix is a
// cross-module PARITY fix and not an import-specific special case.
//
// AFTER the fix: 200 × (11 + 5) = 3200, exit 0.
BEZEL_TEST(xmod_imported_generic_record_generic_component_10489,
           one_module_generic_class_with_generic_component_constructs_spec_14_1) {
    JitResult r = runAot(
        "module Local10489; "
        "public record Bx10489<T>(v: T); "
        "public class Gb10489<T>(f: Bx10489<T>) "
        "  public method Get(): int "
        "    return 11; "
        "  end Get; "
        "  public method Val(): T "
        "    return f.v; "
        "  end Val; "
        "end Gb10489; "
        "public class QLocal10489 "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var b: Bx10489<int> := new Bx10489<int>(5); "
        "      var g := new Gb10489<int>(b); "
        "      total := total + g.Get() + g.Val(); "
        "    end for; "
        "    Console.WriteLine(total.ToString()); "
        "    return total - 3200; "
        "  end Main; "
        "end QLocal10489; ");
    expectClean10489(r, 0, std::string("3200\n"));
}

}  // namespace bezel::module
