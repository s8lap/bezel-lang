// Regression tests for issue #10095 — an expression-bodied GENERIC method
// whose body is a collection literal (`=> [t]`) fails IR VERIFICATION, while
// the block form (`return [t];`) compiles and runs.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §22.2 "Method bodies" (v0.361): "`=> expression` replaces the
//     block" — an expression body IS `{ return expression; }`. So the two
//     spellings of one body must agree, and the arrow body must be lowered
//     as the `return` it stands for.
//   * spec §15.4 "Collection literals" (v0.361): "`return [1, 2, 3]` is
//     admitted when the enclosing method's return type determines the target
//     type" — the literal has NO target type of its own; the CONTEXT (the
//     declared return type) supplies it, and the elements are converted to
//     the declared ELEMENT type.
//   * spec §5.1 "Implicit conversions" (v0.361): `T` is convertible to `T?`
//     (a nullable form of the same type), and §3.6 rule 2 fixes the element
//     category per INSTANTIATION.
//   * spec §14.1 "Generic declarations" (v0.361): an instantiation is the
//     member obtained by substituting the type arguments — so the body that
//     runs at `B<string>` is the MONOMORPHIZED one, not the erased template.
//   * spec §28.3 (v0.361): an `owned` PARAMETER the method never discharges
//     is disposed at the method's end by the affine auto-drop.
//
// THE DEFECT (MEASURED on the base, r30-c1 = b44e23e53).
//
//   The generic method's ARROW body is INLINED into the caller by
//   `emitInlineGenericMethod` (src/codegen/LlvmBackend_Calls2.cpp), whose
//   arrow face lowers the body with `lowerExpr`. §15.4's literal is "not a
//   general expression value", so `lowerExpr` returns NULL for a
//   `CollectionLiteralExpr`: the literal never lowered, the inline route
//   DECLINED, and the CALL SITE fell through to the ERASED TEMPLATE — whose
//   `T`-typed parameter lowers to the i32 placeholder:
//
//       Call parameter type does not match function signature!
//       ptr @.bz.str.71
//        i32  %3 = call ptr @"bz$M.Program$B"(ptr @.bz.str.71)
//       bezelc: codegen error: IR verification failed
//
//   The BLOCK body of the same method took the MONOMORPHISATION route
//   (`emitGenericSpecialization` -> `buildSpecializedMethodFn`), whose
//   `return [t];` reaches the ReturnStmt arm and materialises the literal
//   against the declared return type — so the block form compiled and ran.
//
//   The second half of the defect: even on the monomorphised route the
//   literal's ELEMENT was not converted to the declared element type. The
//   collection's `genericArgs[0]` is the DECLARATION's placeholder (`T?`),
//   and `isNullableValueTy(T?)` is false, so a nullable-VALUE element was
//   stored RAW (a bare `i32`) into the slot the tagged carrier
//   `{i8 hasValue; i32 value}` occupies — 8 bytes — and read back as
//   garbage: `Array<int?>` at `T = int` read 0 for the value 5.
//
//   The third half (the `owned` PARAMETER): the ownership pass analyses a
//   BLOCK body in full and an EXPRESSION body only with the narrow
//   return-position checks, so an arrow body's `owned` parameter never gets
//   the §28.3 auto-drop verdict — the parameter was never disposed and
//   LEAKED on every call (MEASURED: 3200 byte(s) in 200 allocation(s) under
//   ASan — one `Dog` per call).
//
// THE FIX (three halves, one per symptom).
//
//   1. The arrow body of a generic method whose expression is a collection
//      literal takes the SAME route the block body's `return [..];` takes —
//      the monomorphisation route — so §22.2's equivalence holds at the IR
//      level: `=> [t]` and `return [t];` now emit the SAME body (MEASURED:
//      the two specialised functions are byte-identical).
//   2. The literal's element type is resolved through the ACTIVE
//      monomorphization binding before the nullable-carrier test, so the
//      element is converted to the DECLARED element type (§3.6 rule 2,
//      §14.1).
//   3. The `owned` parameter of that arrow body gets the §28.3 auto-drop
//      verdict the block form's body has, so the callee discharges it at its
//      scope end instead of leaking it.
//
// Every row loops 200× (a one-shot build can hide a leak under the
// sanitizer's noise) and reads the DATA the fix builds, so no row can pass
// on a constant. Each shape has TWO rows: `runAot` (the stdout + exit code)
// and `runAotChecked` — the house's ASan/LSan memory net, under which a
// leak (or a use-after-free / double-free) turns the run into `ran == false`.

#include "support/aot_support.hpp"  // runAot / runAotChecked — AOT + ASan/LSan
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The 200× loop — the literal is built and released hundreds of times under
// the sanitizer.
const char* kLoopOpen = "    for var i in 0..<200 do\n";

// ROW 1 — the issue's own repro, with the call in a 200× loop: an
// expression-bodied generic method at `owned Array<T?>`, called at
// `B<string>`.
//
// Base: the compiler ABORTS ("Call parameter type does not match function
// signature!" -> "IR verification failed"), so the program never ran.
// Fixed: the array is built and its Count is 1, once per iteration.
const std::string kIssueRepro =
    std::string("module M10095; "
                "public class Program "
                "  public static method B<T>(t: T): owned Array<T?> => [t]; "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var y := Program.B<string>(\"s\");\n"
    "      Console.WriteLine(y.Count);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 2 — the same method at `T = int`, where the element type `T?` is
// `int?`: a NULLABLE VALUE type, whose representation is the tagged
// `{i8 hasValue; i32 value}` carrier. The element is read back, so the row
// proves the CONVERSION happened (a raw `i32` in an 8-byte carrier reads
// back as garbage).
//
// Base: the program compiled but read 0 for the value 5 (the raw `i32`
// written into the carrier's slot). Fixed: 5.
const std::string kNullableValueElement =
    std::string("module M10095Int; "
                "public class Program "
                "  public static method B<T>(t: T): owned Array<T?> => [t]; "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var y := Program.B<int>(5);\n"
    "      Console.WriteLine(y.Count);\n"
    "      Console.WriteLine(y[0]!);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 3 — the issue's SECOND shape: the element type is a DIFFERENT type
// parameter (`owned Array<U>`) and the element needs a CLASS conversion
// (`where T: U`, `Dog` at `Animal`), with an `owned` parameter.
//
// Base: the compiler ABORTED — the erased template's `i32` parameter
// received the `Dog` pointer. Fixed: the array is built, Count is 1, and
// the `owned` parameter is discharged at the callee's scope end (§28.3) —
// the row that would catch the leak the arrow body used to have.
const std::string kWhereBoundElement =
    std::string("module M10095Where; "
                "public class Animal end Animal; "
                "public class Dog: Animal end Dog; "
                "public class Program "
                "  public static method F<T, U>(t: owned T): owned Array<U> "
                "where T: U => [t]; "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var y := Program.F<Dog, Animal>(new Dog());\n"
    "      Console.WriteLine(y.Count);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// The expected stdout of a 200× loop that prints `line` each time.
std::string repeated(const std::string& line, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += line;
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and the runtime's
// §28.9 over-release check did not fire.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The ASan/LSan memory net (`runAotChecked`): the program ran, exited with
// the expected code, printed the expected output, and LEAKED NOTHING (a leak
// is reported by LeakSanitizer and turns the run into `ran == false`).
void checkedClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO (`B<string>`), with the call repeated 200×.
//
// Base: the compiler ABORTED at IR verification, so the program never ran
// and the row failed on `r.ran`.
// Fixed: "1" per iteration.
// ===========================================================================
BEZEL_TEST(generic_arrow_body_collection_literal_10095,
           the_issue_repro_arrow_body_literal_at_nullable_element) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, repeated("1\n", 200));
}

// The same run under the house's ASan/LSan memory net: the array is freshly
// allocated on every iteration and the `owned` return names the caller as
// its disposer, so this row is what would catch a leak introduced by
// materialising the literal.
BEZEL_TEST(generic_arrow_body_collection_literal_10095,
           the_issue_repro_arrow_body_literal_no_leak) {
    JitResult r = runAotChecked(kIssueRepro);
    checkedClean(r, 0, repeated("1\n", 200));
}

// ===========================================================================
// ROW 2 — the §5.1 CONVERSION the issue names (`T` at `T?`) at a NULLABLE
// VALUE element type, with the ELEMENT read back.
//
// Base: compiled, but the element read 0 for the value 5 — the raw `i32`
// was stored into the 8-byte carrier slot.
// Fixed: "1" and "5" per iteration.
// ===========================================================================
BEZEL_TEST(generic_arrow_body_collection_literal_10095,
           nullable_value_element_is_converted_to_the_declared_type) {
    JitResult r = runAot(kNullableValueElement);
    didNotCrash(r, 0, repeated("1\n5\n", 200));
}

// The same program under the ASan/LSan memory net.
BEZEL_TEST(generic_arrow_body_collection_literal_10095,
           nullable_value_element_is_converted_to_the_declared_type_no_leak) {
    JitResult r = runAotChecked(kNullableValueElement);
    checkedClean(r, 0, repeated("1\n5\n", 200));
}

// ===========================================================================
// ROW 3 — the issue's SECOND shape (`F<T, U>(t: owned T): owned Array<U>
// where T: U => [t]` at `F<Dog, Animal>`): the element is a CLASS at a
// different type parameter, and the parameter is `owned`.
//
// Base: the compiler ABORTED at IR verification (the erased template's `i32`
// parameter received the `Dog` pointer).
// Fixed: "1" per iteration, and the `owned` parameter is discharged at the
// callee's scope end (§28.3) instead of leaking.
// ===========================================================================
BEZEL_TEST(generic_arrow_body_collection_literal_10095,
           where_bound_element_class_conversion_owns_the_parameter) {
    JitResult r = runAot(kWhereBoundElement);
    didNotCrash(r, 0, repeated("1\n", 200));
}

// The same program under the ASan/LSan memory net — the row that would
// catch the `owned` parameter's leak (3200 byte(s) in 200 allocation(s) on
// the arrow body).
BEZEL_TEST(generic_arrow_body_collection_literal_10095,
           where_bound_element_class_conversion_owns_the_parameter_no_leak) {
    JitResult r = runAotChecked(kWhereBoundElement);
    checkedClean(r, 0, repeated("1\n", 200));
}
