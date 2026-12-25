// Regression test for issue #8080 (round 5) -- the IMPORTED half: an
// imported record's member initializer ran TWICE per instance construction in
// the synthesized `Deserialize`'s constructor branch.
//
// THE DEFECT.
//
//   §22.8 (v0.377), verbatim: "Field initializers run exactly once per
//   instance construction. They execute as step 2 of the constructor whose
//   chaining position holds `base(...)` or the implicit `base()` -- the
//   constructor at the end of any `this(...)` chain."
//
//   The deserialization's constructor branch ran the member initializers AT
//   THE SITE (its own replay of the imported member's initializer) and then
//   called the LIBRARY's compiled constructor, which runs the very same
//   initializer as its step 2 -- so the imported member's initializer ran
//   twice, once in each module.
//
//   MEASURED on the round-4 tip of this branch (401e705a2), this test's repro:
//
//       A=3 libcount=2      (the initializer ran twice)
//
//   and on the base (f8dee1c62), where the site-side replay did not exist
//   yet (the weaker loop skipped imported members):
//
//       A=3 libcount=1      (the initializer ran once -- in the library)
//
//   and with this commit:
//
//       A=3 libcount=1      (the initializer runs once, in the library)
//
//   The value the deserialized record reads is unchanged (`A=3`); only the
//   side effect moved back to where §22.8 puts it.
//
// THE ORACLE.
//
//   The row asserts the EXACT stdout of the AOT program -- byte for byte.
//   Exit 0 alone is NOT an oracle: the pre-fix program exits 0 too, with the
//   wrong counter.
//
// The program is built the two-module way (the library compiled to an
// artifact, then imported), because the IMPORTED record's construction is the
// thing under test.
//
// Cite: spec §22.8 (v0.377), §9.8 step 2 (v0.377), §2.5 / §2.8.2 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAotModules / ModuleSource
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The library declares the record and the counter; the app imports it and
// deserializes it.
constexpr const char* kLib8080R5 =
    "module Lib8080R5; "
    "import System.Serialization; "
    "public class Counter "
    "  public static N: int := 0; "
    "end Counter; "
    "public record R: ISerializable, IDeserializable "
    "  public property A: int := Bump(); "
    "  public constructor(a: int) "
    "    A := a; "
    "  end constructor; "
    "  public static method Bump(): int "
    "    Counter.N := Counter.N + 1; "
    "    return 7; "
    "  end Bump; "
    "end R;";

std::string app8080R5(const std::string& body) {
    return "module App8080R5; import System.Serialization; import Lib8080R5; "
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runApp8080R5(const std::string& body) {
    return runAotModules(
        {ModuleSource{"Lib8080R5", kLib8080R5},
         ModuleSource{"App8080R5", app8080R5(body)}},
        "App8080R5");
}

}  // namespace

// ---------------------------------------------------------------------------
// The IMPORTED record's member initializer runs ONCE -- in the library, by
// the compiled constructor the deserialization calls.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_xmod_record_deserialize_constructor_count_8080,
           the_imported_records_member_initializer_runs_once) {
    JitResult r = runApp8080R5(
        "    using var d := new JsonDeserializer(\"{\\\"A\\\": 3}\"); "
        "    var back := R.Deserialize(d); "
        "    Console.WriteLine($\"A={back.A} libcount={Lib8080R5.Counter.N}\"); ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("A=3 libcount=1\n"));
}
