// fix #9446 (§9.5, v0.360) — a `with` over a class-typed BUILT-IN source.
//
// THE DEFECT (#9446). §9.5: "The source expression must be **record-typed**;
// ... A `with` expression whose source is class-typed is a **compile error
// naming this rule** ... The discriminator is the source expression's **type
// kind**, never the presence of `new`."  A built-in CLASS source was never
// rejected: the gate read the source's kind from the COMPILER's user
// `ast::TypeDecl` (`TypeRef::declaration->kind`), and a built-in class has
// NO user TypeDecl — it resolves to a declaration-less Named TypeRef — so
// the gate never fired for ANY built-in class.
//
// MEASURED on r30-c1 (09c810252) with the issue's own repro:
//
//     using var a := new Array<int>();
//     a.Add(1);
//     var b := a with(Count := 2);
//     Console.WriteLine("compiled");
//       -> COMPILES (exit 0, NO diagnostic) and PRINTS "compiled".
//
// THE ROOT CAUSE. The gate is in `src/sema/ExprTypecheck_Exprs.cpp`'s
// `ast::WithExpr` arm; it required `st->declaration` to be non-NULL, so a
// declaration-less built-in source was never classified at all.  The kind now
// comes from the DECLARATION — the spec / stdlib — through
// `src/sema/WithFamily.hpp`'s `withSourceKind`.
//
// THE ROWS. Both rows are RED on the base (09c810252): there the program
// COMPILES CLEAN.  The CONTROL row is green on the base by design (it pins
// what the fix must NOT change) and is red under the plausible wrong fix the
// commit body names.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's literal repro: a `with` over an `Array<int>` — a CLASS
// (stdlib §4: `public class Array<T>`) — must be rejected naming §9.5.
const char* kArraySource =
    "module M; import System; "
    "public class Program "
    "  public static method Main(): int "
    "    using var a := new Array<int>(); "
    "    a.Add(1); "
    "    var b := a with(Count := 2); "
    "    Console.WriteLine(\"compiled\"); "
    "    return 0; "
    "  end Main; "
    "end Program;";

} // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO. §9.5: a class-typed source is a compile error naming
// this rule.
//
// RED on the base: the base compiles it clean and prints "compiled".
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_class_source_9446,
           with_over_an_array_source_is_rejected_9_5) {
    auto r = runAot(kArraySource);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "class-typed"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "§9.5"));
}

// ---------------------------------------------------------------------------
// The same rule over ANOTHER built-in class — `OwningBuffer<T>` (stdlib §4.14:
// `public class OwningBuffer<T>`), whose `with` the base also admitted.
//
// RED on the base: the base compiles it clean.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_class_source_9446,
           with_over_an_owning_buffer_source_is_rejected_9_5) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<byte>(4); "
        "    var c := b with(Length := 2); "
        "    Console.WriteLine(\"compiled\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "class-typed"));
}

// ---------------------------------------------------------------------------
// CONTROL — a USER's own class keeps the rejection it always had, with the
// same diagnostic.
//
// GREEN on the base — and RED under the plausible wrong fix that reworded or
// re-routed the class-source rejection while adding the built-in case.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_builtin_class_source_9446,
           with_over_a_user_class_source_is_still_rejected_9_5) {
    auto r = runAot(
        "module M; import System; "
        "public class Box "
        "  public Count: int; "
        "  public constructor(c: int) Count := c; end constructor; "
        "end Box; "
        "public class Program "
        "  public static method Main(): int "
        "    var b := new Box(1); "
        "    var c := b with(Count := 2); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "class-typed"));
}
