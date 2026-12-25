// Regression test for issue #8080 (round 4) -- the synthesized
// `Deserialize` of a record constructs the record at the STORAGE LEVEL (the
// record declares no constructor that §9.8's "Constructor selection" picks),
// and that construction must run the record's MEMBER INITIALIZERS -- the same
// code a normal construction runs -- for every member the construction does
// not supply a value for.
//
// THE DEFECT.
//
//   §9.8 step 2 (v0.377), verbatim: "A record that declares no explicit
//   constructor is constructed directly from the read components at the
//   storage level -- the same constructor-bypassing construction that `with`
//   (§9.5) and `default(T)` (§17.11) already perform".
//
//   The storage-level construction read the wire's components into the
//   record's slots and left every OTHER member at its zero default: an
//   EXPLICIT field's declared initializer never ran, and neither did a
//   COMBINED record's body member's.
//
//   MEASURED on the round-3 tip (99948fc84), this file's two repros:
//
//       {"A": 3}                      ->  3 0 0        (the initializers lost)
//       {"A": 3, "S": "s1"}          ->  3 s1 0 0     (ditto)
//
//   and with a STRING member the program died reading a null string:
//
//       {"A": 3}                      ->  SIGSEGV
//
//   §9.2's parameterless form (v0.377), verbatim: "The initializers run in
//   declaration order and the result is the value they describe" -- the
//   value a normal construction of the record produces. The deserialized
//   record is that same value, with the wire's components supplied for the
//   members the wire carries.
//
// WHO RUNS, AND WHO DOES NOT.
//
//   * a member READ FROM THE WIRE carries the wire's value -- its initializer
//     does not run (the wire's value IS the member's value);
//   * a `serialized skip` component carries its `default(T)` -- §9.8 step 2,
//     verbatim: "the components bound are the record's components -- the
//     serialized components together with every `serialized skip` component,
//     which binds its `default(T)`" -- so its initializer does not run either;
//   * every OTHER member -- an EXPLICIT field, and a COMBINED record's body
//     members (§9.3: "The auto-generated primary assigns the positional
//     storage only", so a body member is bound by no constructor) -- takes
//     its own DECLARED DEFAULT.
//
//   The initializers are the normal construction's OWN list, run by the same
//   code (`Emitter::emitRecordMemberInitializers`, the preamble loop of
//   `buildRecordValue`); there is no second list of initializers.
//
// THE ORACLE.
//
//   The rows assert the EXACT stdout of the AOT program -- byte for byte.
//   Exit 0 alone is NOT an oracle: the pre-fix program exits 0 too, with the
//   wrong text (0 where the initializer says 7).
//
// Cite: spec §9.8 (v0.377), §9.2 (v0.377), §9.3 (v0.377), §22.8 (v0.377),
// §23.1 (v0.377), §17.11 (v0.377), §36.1 (v0.377), §37.8 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAot / runAotOut / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotOut;

namespace {

std::string progWith(const std::string& decls, const std::string& body) {
    return "module M; " + decls +
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 -- a BODY record (no constructor, no positional fields): the
// initializers of its members the wire does not carry.
//
// The record has no explicit constructor, so §9.8 step 2's storage-level
// construction is the one that runs -- and it runs the initializers.
//
// The INT member reads 7 and the STRING member reads "init"; on the round-3
// tip the int read 0 and the string member held a null pointer (the program
// died reading it).
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_member_initializers_8080,
           a_body_record_takes_the_declared_default_of_the_members_the_wire_does_not_carry) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record R: ISerializable, IDeserializable "
        "  public property A: int; "
        "  public equality skip _i: int := 7; "
        "  public equality skip _s: string := \"init\"; "
        "end R; ",
        "    using var d := new JsonDeserializer(\"{\\\"A\\\": 3}\"); "
        "    var back := R.Deserialize(d); "
        "    Console.WriteLine($\"{back.A} {back._i} {back._s}\"); ")),
        std::string("3 7 init"));
}

// ---------------------------------------------------------------------------
// Row 2 -- a COMBINED record: an EXPLICIT field and a BODY property.
//
// §9.3 (v0.377): "The auto-generated primary assigns the positional storage
// only" -- so the body property `Q` and the explicit field `_x` are bound by
// no constructor, and the storage-level construction gives each its own
// declared default (4 and 9). On the round-3 tip both read 0.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_member_initializers_8080,
           a_combined_record_takes_the_declared_default_of_its_explicit_field_and_body_property) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record R(A: int, S: string): ISerializable, IDeserializable "
        "  public property Q: int := 4; "
        "  public equality skip _x: int := 9; "
        "end R; ",
        "    using var d := new JsonDeserializer(\"{\\\"A\\\": 3, "
        "\\\"S\\\": \\\"s1\\\"}\"); "
        "    var back := R.Deserialize(d); "
        "    Console.WriteLine($\"{back.A} {back.S} {back.Q} {back._x}\"); ")),
        std::string("3 s1 4 9"));
}
