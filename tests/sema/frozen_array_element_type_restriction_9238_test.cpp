// fix #9238 (stdlib §4.19 / spec §3.6 rule 2, v0.361): `FrozenArray<T>`'s
// element-type restriction was NOT implemented, so a FUNCTION element type
// (and a CLASS one) was accepted — the instantiation ran.
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states: "`T` is restricted by the compiler to **sendable value types and
// `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
// checked at instantiation per language spec §3.6): *'FrozenArray<T> requires
// a sendable value type or string; T is not eligible. For class elements,
// frozen ownership trees are a designed future extension.'*"
//
// A function value is NEVER sendable (spec §30.14: "their captures are
// borrows of the origin domain's scopes"), and a class is not a value type at
// all, so both are rejected at the instantiation.
//
// ORACLE: `runAot` (the AOT pipeline). Every row here is a REJECTION row:
// the program's verdict is a compile-time error, so the rows assert the
// SPECIFIC §4.19 diagnostic BY TEXT (not the mere presence of an error) — a
// rejection for an unrelated reason cannot pass. `failedAtCompileTimeWithRealLocation`
// asserts the diagnostic carries a real source location (not the 0:0
// placeholder a synthetic diagnostic carries).
//
// The MUST-STILL-ADMIT controls (`FrozenArray<int>`, `FrozenArray<string>`,
// `FrozenArray<Record>`, `FrozenArray<Enum>`) are green on the base too, so
// they are NOT gtest rows (a green-on-base row pins nothing); they live in
// the lane's corpus-candidates directory with the deciding spec sentence.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §4.19 diagnostic, VERBATIM as the stdlib quotes it — with the `T` of
// the quoted message spelled as the TYPE ARGUMENT at the instantiation (stdlib
// §4.19, v0.377: "In the message, `T` stands for the type argument at the
// instantiation"; fix #10922). Asserted by TEXT, so a rejection for an
// unrelated reason (a wrong arity, an unresolved name, a §5.1 conversion
// failure) cannot pass.
//
// `element` is the offending type argument the instantiation names: the rows
// below spell the element each of their programs forms — a function type, a
// class, a generic value record — so the row pins the ARGUMENT the message
// names, not only the message's shape.
bool hasFrozenArrayElementRejection(const JitResult& r, const char* element) {
    const std::string head = std::string("FrozenArray<") + element +
                             "> requires a sendable value type or string; " +
                             element + " is not eligible";
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(head) != std::string::npos &&
            d.message.find("4.19") != std::string::npos)
            return true;
    return false;
}

// The issue's LITERAL repro (#9238's "MEASURED" program): a
// `FrozenArray<() -> int>` over a function element type, built in a 200-iteration
// loop. On the base it compiles, runs and prints 400; with the fix it is
// rejected at the instantiation.
const char* kFunctionElementRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var fs: Array<() -> int> := new Array<() -> int>();\n"
    "      fs.Add(lambda() => 2);\n"
    "      using var z := FrozenArray<() -> int>.From(fs);\n"
    "      fs.Clear();\n"
    "      total := total + z[0]();\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The CLASS twin of the same rule: §4.19 excludes class elements ("For class
// elements, frozen ownership trees are a designed future extension").
const char* kClassElementRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var z := FrozenArray<Dog>.From(a);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The ANNOTATION spelling of the same instantiation: §3.6 rule 2 makes the
// check a per-instantiation one, so it is read at EVERY site that names
// `FrozenArray<T>` — a typed local included, not only the factory call.
const char* kAnnotationRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    using var fs: Array<() -> int> := new Array<() -> int>();\n"
    "    fs.Add(lambda() => 2);\n"
    "    using var z: FrozenArray<() -> int> :=\n"
    "      FrozenArray<() -> int>.From(fs);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The BARE spelling: `FrozenArray.From(src)` infers T from the source
// array's element type (#5353), so the inferred element type is the element
// type this instantiation names — and §4.19's restriction is read on it too.
const char* kBareFromRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    using var fs: Array<() -> int> := new Array<() -> int>();\n"
    "    fs.Add(lambda() => 2);\n"
    "    using var z := FrozenArray.From(fs);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// CONTROL 1 (fix-forward of the #9238 commit's false rejection, #9982): a
// GENERIC value record over a sendable argument is a sendable value type
// (§4.19), so `FrozenArray<Box<int>>` is admitted. The first #9238 commit
// weighed `Box<int>` with the §30.14 record branch, which reads a generic
// record's fields as the bare `T` (#9982), and rejected it.
const char* kGenericRecordElementAdmitted =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public record Box<T>(V: T);\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Box<int>> := [new Box<int>(7)];\n"
    "    using var z := FrozenArray<Box<int>>.From(a);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// CONTROL 2: the stdlib value records (`Range<int>`, `DateTime`, `TimeSpan`,
// `DateOnly`, `TimeOnly`, `Guid`) are NOT rejected: §30.14 names them as
// sendable value types (v0.368, #10002).
const char* kStdlibValueRecordsAdmitted =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    using var r: Array<Range<int>> := [0..<3];\n"
    "    using var d: Array<DateTime> := new Array<DateTime>();\n"
    "    using var t: Array<TimeSpan> := new Array<TimeSpan>();\n"
    "    using var o: Array<DateOnly> := new Array<DateOnly>();\n"
    "    using var m: Array<TimeOnly> := new Array<TimeOnly>();\n"
    "    using var g: Array<Guid> := new Array<Guid>();\n"
    "    using var zr := FrozenArray<Range<int>>.From(r);\n"
    "    using var zd := FrozenArray<DateTime>.From(d);\n"
    "    using var zt := FrozenArray<TimeSpan>.From(t);\n"
    "    using var zo := FrozenArray<DateOnly>.From(o);\n"
    "    using var zm := FrozenArray<TimeOnly>.From(m);\n"
    "    using var zg := FrozenArray<Guid>.From(g);\n"
    "    Console.WriteLine(zr.Length + zd.Length + zt.Length + zo.Length + zm.Length + zg.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

}  // namespace

// The issue's literal repro: a FUNCTION element type is rejected at the
// instantiation with stdlib §4.19's diagnostic.
//
// WITHOUT the fix: the program compiles, runs and prints 400 — the row fails
// on "no §4.19 diagnostic".
BEZEL_TEST(frozen_array_element_type_restriction_9238,
           function_element_type_rejected_spec_4_19) {
    JitResult r = runAot(kFunctionElementRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "() -> int"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The CLASS twin: rejected with the same §4.19 diagnostic.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_type_restriction_9238,
           class_element_type_rejected_spec_4_19) {
    JitResult r = runAot(kClassElementRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The ANNOTATION spelling: the restriction is read at every site that names
// `FrozenArray<T>` (§3.6 rule 2), the typed local included.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_type_restriction_9238,
           annotation_spelling_rejected_spec_3_6) {
    JitResult r = runAot(kAnnotationRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "() -> int"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The BARE spelling: the inferred element type is the element type the
// instantiation names.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_type_restriction_9238,
           bare_from_inferred_element_rejected_spec_4_19) {
    JitResult r = runAot(kBareFromRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "() -> int"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// CONTROL 1: `FrozenArray<Box<int>>` is admitted (§4.19: a sendable value
// type; #9982). RED on the first #9238 commit (1c89e0d9d), which rejected it
// with the §4.19 diagnostic — the wrong fix this row catches; GREEN on the
// base and on the fix-forward.
BEZEL_TEST(frozen_array_element_type_restriction_9238,
           generic_value_record_element_admitted_spec_4_19) {
    JitResult r = runAot(kGenericRecordElementAdmitted);
    BEZEL_EXPECT_FALSE(hasFrozenArrayElementRejection(r, "Box<int>"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}

// CONTROL 2: the stdlib value records are not rejected (§30.14 names them as
// sendable, v0.368, #10002). RED on 1c89e0d9d (which rejected Range<int>,
// DateTime, TimeSpan, DateOnly, TimeOnly and Guid); GREEN on the base and on
// the fix-forward.
BEZEL_TEST(frozen_array_element_type_restriction_9238,
           stdlib_value_record_elements_not_rejected_issue_10002) {
    JitResult r = runAot(kStdlibValueRecordsAdmitted);
    BEZEL_EXPECT_FALSE(hasFrozenArrayElementRejection(r, "Range<int>"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}
