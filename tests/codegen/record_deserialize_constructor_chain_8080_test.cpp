// Regression test for issue #8080 (round 5) -- the synthesized
// `Deserialize` of a record whose §9.8-selected constructor CHAINS via
// `this(...)` ran the record's member initializers TWICE per instance
// construction.
//
// THE DEFECT.
//
//   §22.8 (v0.377), verbatim: "Field initializers run exactly once per
//   instance construction. They execute as step 2 of the constructor whose
//   chaining position holds `base(...)` or the implicit `base()` -- the
//   constructor at the end of any `this(...)` chain."
//
//   The synthesized `Deserialize`'s CONSTRUCTOR branch ran the member
//   initializers AT THE SITE and then called the compiled constructor, which
//   runs them as its step 2 -- so the initializer ran twice: the site's copy
//   and the constructor's own. For a `this(...)`-chaining constructor the
//   compiled constructor skips its own step 2 and its CHAIN TARGET runs it,
//   so the site's copy was the only one the site could see -- and the
//   deserialization still ran it twice.
//
//   MEASURED on the round-4 tip of this branch (401e705a2), this file's repro:
//
//       new R(5)          ->  5 1 n=1      (the normal construction: once)
//       R.Deserialize(d)  -> 40 2 n=2      (the deserialization: TWICE)
//
//   and with this commit:
//
//       new R(5)          ->  5 1 n=1
//       R.Deserialize(d)  -> 40 1 n=1
//
//   The normal construction had the `this(...)`-chain gate all along (its
//   `this(...)` chain target runs the initializers, so the site must not);
//   the deserialization's constructor branch called the initializer loop
//   without that gate. Both now ask the ONE owner of the decision
//   (`recordMemberInitializersRunHere`), so the two paths cannot disagree.
//
//   The same §22.8 violation is visible WITHOUT a chain (the compiled
//   constructor's own step 2 runs them), so row 2 pins that shape too.
//
// THE ORACLE.
//
//   The rows assert the EXACT stdout of the AOT program -- byte for byte.
//   Exit 0 alone is NOT an oracle: the pre-fix program exits 0 too, with the
//   wrong counter.
//
// Cite: spec §22.8 (v0.377), §9.8 step 2 (v0.377), §9.2 (v0.377),
// §22.7 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAot / runAotOut / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotOut;

namespace {

// The counter class and the record; `ctors` is the record's constructor
// list (the two shapes differ only there).
std::string progWith(const std::string& ctors) {
    return "module M; "
           "import System.Serialization; "
           "public class Counter "
           "  public static N: int := 0; "
           "  public static method Next(): int "
           "    N := N + 1; "
           "    return N; "
           "  end Next; "
           "end Counter; "
           "public record R: ISerializable, IDeserializable "
           "  public property A: int := 0; "
           "  public equality skip X: int := Counter.Next(); " +
           ctors +
           "end R; "
           "public class Program "
           "  public static method Main(): int "
           "    Counter.N := 0; "
           "    var r0 := new R(5); "
           "    var n0 := Counter.N; "
           "    Counter.N := 0; "
           "    using var d := new JsonDeserializer(\"{\\\"A\\\": 40}\"); "
           "    var r := R.Deserialize(d); "
           "    Console.WriteLine($\"{r0.A} {r0.X} n={n0} / "
           "{r.A} {r.X} n={Counter.N}\"); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 -- the coordinator's shape: the selected constructor CHAINS via
// `this(...)`.
//
// §22.8: the initializers execute as step 2 of the constructor at the END of
// the chain -- so they run ONCE, and the deserialization's counter reads 1,
// exactly like the normal construction's.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_chain_8080,
           a_this_chaining_constructor_runs_the_member_initializers_once) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "  public constructor(a: int) this(a, 0); end constructor; "
        "  public constructor(a: int, k: int) "
        "    A := a + k; "
        "  end constructor; ")),
        std::string("5 1 n=1 / 40 1 n=1"));
}

// ---------------------------------------------------------------------------
// Row 2 -- the same rule WITHOUT a chain: the compiled constructor runs the
// initializers as its own step 2, so the deserialization runs them once too.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_chain_8080,
           a_non_chaining_constructor_runs_the_member_initializers_once) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "  public constructor(a: int) "
        "    A := a; "
        "  end constructor; ")),
        std::string("5 1 n=1 / 40 1 n=1"));
}
