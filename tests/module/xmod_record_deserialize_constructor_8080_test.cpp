// Regression test for issue #8080 -- the IMPORTED half: a record
// imported into another module is deserialized through ITS constructor, and
// the explicit field the constructor computes holds its value on read.
//
// THE DEFECT.
//
//   The synthesized `Deserialize` of a record matched a constructor against
//   the count of the record's whole STORAGE, so a record with an EXPLICIT
//   field never matched its constructor and the deserialization fell through
//   to the storage-level construction: the constructor's body never ran, and
//   the explicit field held no value on read.
//
//   The imported half is its own shape: the importing module has no AST for
//   the imported record, so the component list and the constructor selection
//   must both be read from the imported symbols -- and the record's
//   synthesized `Deserialize` is emitted in the module that DECLARES the
//   record, so the constructor call happens there.
//
//   MEASURED on the base (r30-c1 / f8dee1c6), this test's repro:
//
//       {"Lo":1,"Hi":5,"_cachedLen":4}   (base: the explicit field on the wire)
//       1 5 4
//
//   and with the explicit field off the wire (the round-1 half of this issue)
//   but the constructor still unmatched:
//
//       1 5 0                           (the constructor never ran)
//
// THE ORACLE.
//
//   The row asserts the EXACT stdout of the AOT program -- the wire AND the
//   values, byte for byte. Exit 0 alone is NOT an oracle: the pre-fix
//   program exits 0 too, with the wrong values.
//
// The program is built the two-module way (the library compiled to an
// artifact, then imported), because the IMPORTED record's construction is the
// thing under test.
//
// Cite: spec §9.8 (v0.377), §9.2 (v0.377), §2.5 / §2.6 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAotModules / ModuleSource
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The library declares the record; the app imports it and round-trips it.
constexpr const char* kLib8080 =
    "module Lib8080; "
    "import System.Serialization; "
    "public record Interval: ISerializable, IDeserializable "
    "  public readonly property Lo: int; "
    "  public readonly property Hi: int; "
    "  private equality skip _cachedLen: int; "
    "  public constructor(lo: int, hi: int) "
    "    Lo := lo; "
    "    Hi := hi; "
    "    _cachedLen := hi - lo; "
    "  end constructor; "
    "  public method CachedLen(): int => _cachedLen; "
    "end Interval;";

std::string app8080(const std::string& body) {
    return "module App8080; import System.Serialization; import Lib8080; "
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runApp8080(const std::string& body) {
    return runAotModules(
        {ModuleSource{"Lib8080", kLib8080}, ModuleSource{"App8080", app8080(body)}},
        "App8080");
}

}  // namespace

// ---------------------------------------------------------------------------
// The IMPORTED record: the wire carries the components only (§9.8: an
// explicit field was never a serialized component), and the values that come
// back include the explicit field's own -- the constructor's.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_xmod_record_deserialize_constructor_8080,
           the_imported_record_is_deserialized_through_its_constructor) {
    JitResult r = runApp8080(
        "    var r := new Interval(1, 5); "
        "    using var s := new JsonSerializer(); "
        "    r.Serialize(s); "
        "    Console.WriteLine(s.ToString()); "
        "    using var d := new JsonDeserializer(s.ToString()); "
        "    var back := Interval.Deserialize(d); "
        "    Console.WriteLine($\"{back.Lo} {back.Hi} {back.CachedLen()}\"); ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                     std::string("{\"Lo\":1,\"Hi\":5}\n1 5 4\n"));
}
