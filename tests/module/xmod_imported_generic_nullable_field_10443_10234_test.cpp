// Spec-derived regression test for issues #10443 and #10234.
//
// §7.2 (the nullable carrier of a primitive type argument) / §7.4 (the `!` /
// `??` unwrap of the carrier's tag) / §14.1 (the type argument) / §2.8.3
// rule 4 (one runtime type identity per monomorphization, "regardless of
// which artifact produced the value"), v0.361.
//
// THE DEFECT, ONE ROOT, TWO SYMPTOMS. An IMPORTED generic class whose storage
// holds a `T?` field, instantiated in the importing module at a PRIMITIVE type
// argument, lost the nullable carrier in the IMPORTER: the importer lowered the
// imported `T?` to the bare substituted type (`int`), while the EXPORTER's
// erased template keeps the `{i8 hasValue, i32 value}` carrier. The two
// artifacts therefore disagreed about the class's storage layout, and the two
// symptoms are what that disagreement looks like:
//
//   #10443 — the COMPILER CRASHES. The importer's field read produced an
//     `i32` where sema had typed the read `int?`, so the `!` unwrap called
//     `Emitter::nullablePrimHasValue` on a NON-aggregate. `CreateExtractValue`
//     on a non-aggregate yields a null result type, and the compiler died with
//     SIGSEGV inside `llvm::Value::setName` (#10443, exit 139).
//
//   #10234 — the WRONG VALUE, silently. The importer's own layout check
//     (`instanceLayoutDiffersFromErasedTemplate`) compared the importer's two
//     WRONG layouts (`{i32}` against `{i32}`), concluded "identical to the
//     erased template", and let the EXPORTER's erased body into the dispatch
//     slot. That body GEPs the EXPORTER's offsets, so the class's own `int`
//     field was read at the exporter's offset and answered 0 — a direct call
//     and a direct field read on the same object returned the right value
//     (#10234, "prints 0 then 42; expected 42 twice").
//
// WHY THE IMPORTER'S `T?` LOST THE CARRIER. `Emitter::lowerTypeRef` lowers a
// NULLABLE bare type parameter (`T?`) through the arm that keeps the carrier,
// but that arm recognized only the PARSED shape of the reference (one carrying
// an `astNode`). An imported field's type carries NO `astNode` — the loader
// restores the parameter NAME in `importedName` (the shape #428's Named-case
// arm already resolves for the NON-nullable `T`) — so the arm was skipped and
// the field fell through to the Named case, which resolves the name through
// `genericSubst_` and DROPS the nullability.
//
// ORACLE. `runAotModules` — the multi-module `runAot` (#6379): a real
// `bezelc -c` of the library, a real `--import` of that artifact by the app,
// and a native run of the linked executable. The third row is the ASan leg
// (`runAotModulesChecked`): the pre-fix importer's object was 4 bytes smaller
// than the exporter's, so the exporter's erased body read the class's `int`
// field PAST the end of the importer's allocation — the wrong value of #10234
// is, under the sanitizer, a heap-buffer-overflow.
//
// The values are kept < 256 (the observable is the exit status) and NEVER 0:
// #10234's whole signature is a silent 0, so an expected value of 0 would
// prove nothing.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// The library of #10443: an IMPORTED generic class whose storage holds a
// `T?` field. §7.2 — a nullable primitive is a TAGGED value, not a bare one.
const char* kBoxLib =
    "module BoxLib;\n"
    "public class Box<T>\n"
    "  public value: T?;\n"
    "  public constructor(v: T) value := v; end constructor;\n"
    "end Box;\n";

// The library of #10234: the same `T?` field, plus a class-typed field after
// it, so the dispatch reads a field that sits BEYOND the carrier.
const char* kG9Lib =
    "module L9;\n"
    "public interface I9 method Twice(): int; end I9;\n"
    "public class G9<T>: I9\n"
    "  public _t: T?;\n"
    "  public _w: int := 21;\n"
    "  public method Twice(): int return _w * 2; end Twice;\n"
    "end G9;\n";

}  // namespace

// ===========================================================================
// #10443 — the ISSUE'S OWN REPRO. An imported generic with a `T?` field,
// instantiated at `int`, whose field is unwrapped with `!`.
//
// Pre-fix the COMPILER died: `bezelc -c` on the importer exited 139 (SIGSEGV)
// inside `Emitter::nullablePrimHasValue`, so the program never ran and
// `r.ran` was false. §7.4 — `!` reads the carrier's tag and raises
// NullReferenceException when it is clear; §7.2 — the carrier of a primitive
// type argument is `{i8, i32}`, not the bare `i32`.
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_nullable_field_10443_10234,
           bang_unwrap_reads_the_imported_carrier_spec_7_4) {
    const char* app =
        "module App;\n"
        "import BoxLib;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new Box<int>(42);\n"
        "    Console.WriteLine(b.value!);\n"
        "    return b.value!;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotModules(
        {ModuleSource{"BoxLib", kBoxLib}, ModuleSource{"App", app}}, "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n");
    BEZEL_EXPECT_EQ(r.exitCode, 42);
}

// ===========================================================================
// #10234 — the ISSUE'S OWN REPRO. The same `T?` field, but read through an
// INTERFACE dispatch: `d.Twice()` must answer 42, not 0.
//
// Pre-fix the program ran and printed `0` then `42`: the dispatch slot held
// the EXPORTER's erased body, which GEPs the exporter's offsets, so the class's
// own `int` field was read as 0. The `<bool>` instantiation is in the same
// program because the defect is not specific to `int` — §2.8.3 rule 4 requires
// ONE runtime type identity per monomorphization "regardless of which artifact
// produced the value", and the second instantiation is what shows that the
// dispatch consults the right one.
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_nullable_field_10443_10234,
           interface_dispatch_reads_the_class_field_spec_2_8_3) {
    const char* app =
        "module A9; import L9;\n"
        "public class M\n"
        "  public static method Main(): int\n"
        "    using var gi := new G9<int>();\n"
        "    var d: I9 := gi;\n"
        "    Console.WriteLine(d.Twice());\n"
        "    using var gb := new G9<bool>();\n"
        "    var e: I9 := gb;\n"
        "    Console.WriteLine(e.Twice());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end M;\n";
    auto r = runAotModules(
        {ModuleSource{"L9", kG9Lib}, ModuleSource{"A9", app}}, "A9");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n42\n");
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// ===========================================================================
// THE ASAN LEG — the same dispatch under the generated-code sanitizer.
//
// The pre-fix disagreement was a SIZE disagreement, not only a typing one: the
// importer's `T?` slot was the bare `i32` (4 bytes) where the exporter's
// erased template keeps the `{i8, i32}` carrier (8 bytes), so every field
// after it sat at a different offset AND the object was 4 bytes too small.
// The exporter's erased body therefore read the class's `int` field PAST the
// end of the importer's allocation: #10234's silent 0 is, under ASan, a
// heap-buffer-overflow. §22.8 (the field's storage) / §2.8.3 rule 4.
//
// This row is the memory oracle for the layout half of the fix; it is a
// separate row because the sanitizer leg and the plain leg fail DIFFERENTLY
// on the pre-fix code (a redzone report vs a wrong value), and a row that
// only pins one of them would not see the other.
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_nullable_field_10443_10234,
           interface_dispatch_layout_under_asan_spec_22_8) {
    const char* app =
        "module A9; import L9;\n"
        "public class M\n"
        "  public static method Main(): int\n"
        "    using var gi := new G9<int>();\n"
        "    var d: I9 := gi;\n"
        "    Console.WriteLine(d.Twice());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end M;\n";
    auto r = runAotModulesChecked(
        {ModuleSource{"L9", kG9Lib}, ModuleSource{"A9", app}}, "A9");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n");
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}
