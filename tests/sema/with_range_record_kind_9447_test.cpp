// fix #9447 (§9.5, §16.3, v0.360) — a `with` over a `Range<T>` is not a
// class-typed source.
//
// THE DEFECT (#9447). §9.5: "The source expression must be **record-typed**;
// ... A `with` expression whose source is class-typed is a **compile error
// naming this rule**."  `Range<T>` is a RECORD — spec §16.3: "`Range<T>` is a
// compiler-intrinsic record", stdlib §9.8: "`Range<T>` is a compiler-intrinsic
// record", and the declaration itself is `public record Range<T>:
// IEnumerable<T>`.  But the compiler's SYNTHETIC `TypeSymbol` for it
// hard-wires `kind = Class`, and the §9.5 gate read exactly that bit — so the
// source was reported as class-typed.
//
// MEASURED on r30-c1 (09c810252) with the issue's own repro:
//
//     var r := 1..5;
//     var s := r with(End := 9);
//       -> REJECTED with "`with` requires a record-typed source; this source
//          is class-typed (§9.5, v0.188) — …" — the source's REAL kind
//          misstated.
//
// THE FIX. The source's kind is decided by the DECLARATION (the spec /
// stdlib), not by the compiler's representation of it: `src/sema/
// WithFamily.hpp`'s `withSourceKind` reads a built-in source's kind from the
// name the spec / stdlib declares it under, so `Range<T>` is record-typed.
// The §9.5 copy of an intrinsic record's storage is not minted by this
// compiler yet, so the diagnostic states the source's REAL kind — it must
// never report a record-typed source as class-typed.
//
// THE ROWS. The row below is RED on the base (09c810252): there the
// diagnostic says "class-typed".  The CONTROL row is green on the base by
// design (it pins what the fix must NOT change) and is red under the
// plausible wrong fix the commit body names.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's literal repro: a `with` over a `Range<int>` — a RECORD (spec
// §16.3 / stdlib §9.8).
const char* kRangeSource =
    "module M; import System; "
    "public class Program "
    "  public static method Main(): int "
    "    var r := 1..5; "
    "    var s := r with(End := 9); "
    "    Console.WriteLine(s.End); "
    "    return 0; "
    "  end Main; "
    "end Program;";

} // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO. The diagnostic must state the source's REAL kind —
// record-typed — and must NOT call a record-typed source class-typed.
//
// RED on the base: the base says "class-typed".
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_kind_9447,
           with_over_a_range_source_is_not_reported_class_typed_9_5) {
    auto r = runAot(kRangeSource);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The source's REAL kind (spec §16.3: `public record Range<T>`).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`with` requires a record-typed source; this source is "
           "record-typed"));
    // ... and NEVER the class-source wording for a record-typed source.
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "this source is class-typed"));
}

// ---------------------------------------------------------------------------
// CONTROL — a USER's own class keeps the class-source rejection it always
// had.
//
// GREEN on the base — and RED under the plausible wrong fix that exempted
// every non-user-declared source from the class-source rejection (which
// would have let a built-in class through).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_kind_9447,
           with_over_a_user_class_source_is_still_class_typed_9_5) {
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
