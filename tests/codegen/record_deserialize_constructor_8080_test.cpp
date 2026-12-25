// Regression test for issue #8080 -- the synthesized `Deserialize` of a
// RECORD must construct the record by the constructor that §9.8
// "Constructor selection" selects, so every value the constructor computes
// comes back on read.
//
// THE DEFECT.
//
//   The synthesized `Deserialize` of a record matched a constructor against
//   the WRONG set: it compared the constructor's parameter count against the
//   count of the record's whole STORAGE (the component vector is 1:1 with
//   the record's struct), so a record with an explicit field never matched
//   its constructor and the deserialization fell through to the storage-level
//   construction. The constructor's body never ran.
//
//   MEASURED on the base (r30-c1 / f8dee1c6), this test's repro:
//
//       {"Lo":1,"Hi":5,"_cachedLen":4}  /  1 5 4     (base: the ctor ran? no)
//       {"Lo":1,"Hi":5}                /  1 5 0     (the ctor never ran)
//
//   The explicit field held no value on read, because nothing ever computed
//   it: the constructor is what computes it.
//
//   §9.8 step 2 (v0.377), verbatim: "A record that declares one or more
//   explicit constructors is constructed by *Constructor selection* (above):
//   the components bound are the record's components -- the serialized
//   components together with every `serialized skip` component, which binds
//   its `default(T)` -- and the candidates are the explicit constructors, or,
//   when no explicit constructor matches, the auto-generated primary of a
//   record declaring positional fields (§9.3)."
//
//   The components BOUND are the record's COMPONENTS -- its auto-properties
//   and its positional fields -- and NOT every storage member. The bound set
//   the code matched against is now the same list sema's constructor-
//   selection check matches against (TypeResolution_Checks.cpp), and BOTH
//   synthesized-`Deserialize` paths (the record's and the class's) read ONE
//   matcher (`symbol_queries::selectDeserializeConstructor`).
//
// THE ORACLE.
//
//   The rows assert the EXACT stdout of the AOT program -- byte for byte.
//   Exit 0 alone is NOT an oracle: the pre-fix program exits 0 too, with the
//   wrong text (the explicit field's value is 0 where the constructor
//   computes 4).
//
//   The MEMORY row runs the CONSTRUCTION path under the checked ASan/LSan
//   oracle (`runAotChecked`), 200 turns.
//
// Cite: spec §9.8 (v0.377), §9.2 (v0.377), §9.3 (v0.377), §22.16 (v0.377),
// §2.15 (v0.377), §28.9 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAot / runAotOut / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

// The record under test: two auto-properties and an `equality skip` explicit
// field (the shape §9.8's clause admits), whose constructor computes the
// explicit field.
constexpr const char* kIntervalLib =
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
    "end Interval; ";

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
// Row 1 -- the INT explicit field: the constructor's own value, 4 (not 0).
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           body_record_with_an_explicit_int_field_is_constructed_by_its_ctor) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        kIntervalLib,
        "    using var d := new JsonDeserializer(\"{\\\"Lo\\\": 1, "
        "\\\"Hi\\\": 5}\"); "
        "    var back := Interval.Deserialize(d); "
        "    Console.WriteLine($\"{back.Lo} {back.Hi} {back.CachedLen()}\"); ")),
        std::string("1 5 4"));
}

// ---------------------------------------------------------------------------
// Row 2 -- the STRING explicit field: the constructor's own value. A string
// field the constructor does not assign holds a null pointer, so the
// pre-fix program read a null string.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           body_record_with_an_explicit_string_field_is_constructed_by_its_ctor) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record Named: ISerializable, IDeserializable "
        "  public readonly property Lo: int; "
        "  private equality skip _name: string; "
        "  public constructor(lo: int) "
        "    Lo := lo; "
        "    _name := $\"n{lo}\"; "
        "  end constructor; "
        "  public method Name(): string => _name; "
        "end Named; ",
        "    using var d := new JsonDeserializer(\"{\\\"Lo\\\": 1}\"); "
        "    var back := Named.Deserialize(d); "
        "    Console.WriteLine($\"{back.Lo} {back.Name()}\"); ")),
        std::string("1 n1"));
}

// ---------------------------------------------------------------------------
// Row 3 -- the INLINE-ARRAY explicit field: the constructor's own values.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           body_record_with_an_explicit_inline_array_field_is_constructed_by_its_ctor) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record Buf: ISerializable, IDeserializable "
        "  public readonly property Lo: int; "
        "  private equality skip _buf: [4] int; "
        "  public constructor(lo: int) "
        "    Lo := lo; "
        "    _buf[0] := lo; "
        "    _buf[3] := 9; "
        "  end constructor; "
        "  public method Buf0(): int => _buf[0]; "
        "  public method Buf3(): int => _buf[3]; "
        "end Buf; ",
        "    using var d := new JsonDeserializer(\"{\\\"Lo\\\": 1}\"); "
        "    var back := Buf.Deserialize(d); "
        "    Console.WriteLine($\"{back.Lo} {back.Buf0()} {back.Buf3()}\"); ")),
        std::string("1 1 9"));
}

// ---------------------------------------------------------------------------
// Row 4 -- an explicit field with a DECLARED INITIALIZER: the field the
// constructor does not assign keeps its own declared default (7), exactly as
// `new` construction leaves it.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           body_records_explicit_field_keeps_its_declared_initializer) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record Init: ISerializable, IDeserializable "
        "  public readonly property Lo: int; "
        "  private equality skip _a: int := 7; "
        "  public constructor(lo: int) "
        "    Lo := lo; "
        "  end constructor; "
        "  public method A(): int => _a; "
        "end Init; ",
        "    using var d := new JsonDeserializer(\"{\\\"Lo\\\": 1}\"); "
        "    var back := Init.Deserialize(d); "
        "    Console.WriteLine($\"{back.Lo} {back.A()}\"); ")),
        std::string("1 7"));
}

// ---------------------------------------------------------------------------
// Row 5 -- a record with a `serialized skip` component AND an explicit field.
//
// The `serialized skip` component is BOUND (§9.8 step 2: "the components
// bound are the record's components -- the serialized components together
// with every `serialized skip` component, which binds its `default(T)`"),
// and the explicit field is not a component at all.
//
// On the base the constructor is not reached at all (the wire change already
// keeps the explicit field off the wire, so the base's reader expects a
// field that never comes and raises a missing-component
// `SerializationException`): the program prints nothing and exits 70.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           a_record_with_a_skipped_component_and_an_explicit_field_is_constructed_by_its_ctor) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record R: ISerializable, IDeserializable "
        "  public readonly property Lo: int; "
        "  public readonly property Skipped: int serialized skip; "
        "  private equality skip _n: int; "
        "  public constructor(lo: int, skipped: int) "
        "    Lo := lo; "
        "    Skipped := skipped + 100; "
        "    _n := lo + skipped; "
        "  end constructor; "
        "  public method N(): int => _n; "
        "end R; ",
        "    using var d := new JsonDeserializer(\"{\\\"Lo\\\": 1}\"); "
        "    var back := R.Deserialize(d); "
        "    Console.WriteLine($\"{back.Lo} {back.Skipped} {back.N()}\"); ")),
        std::string("1 100 1"));
}

// ---------------------------------------------------------------------------
// Row 6 -- a contract clause that FAULTS rather than evaluating `false`: the
// fault propagates AS ITSELF (§22.16).
//
// The record carries an explicit field, so on the base the constructor is
// never reached and the clause never faults (the program prints the value).
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           a_record_contracts_clause_that_faults_propagates_as_itself) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "import System.Serialization; "
        "public record R: ISerializable, IDeserializable "
        "  public readonly property Lo: int; "
        "  private equality skip _n: int; "
        "  public constructor(lo: int) "
        "    requires(10 / (lo - 5) > 0) "
        "    Lo := lo; "
        "    _n := 1; "
        "  end constructor; "
        "  public method N(): int => _n; "
        "end R; ",
        "    var seen := \"none\"; "
        "    try "
        "      using var d := new JsonDeserializer(\"{\\\"Lo\\\": 5}\"); "
        "      var back := R.Deserialize(d); "
        "      seen := $\"value {back.Lo} {back.N()}\"; "
        "    catch "
        "      SerializationException => seen := \"SER\";, "
        "      DivideByZeroException => seen := \"DBZ\"; "
        "    end; "
        "    Console.WriteLine(seen); ")),
        std::string("DBZ"));
}

// ---------------------------------------------------------------------------
// Row 7 -- the MEMORY row: the CONSTRUCTION path, 200 turns, under the
// checked ASan/LSan oracle.
//
// The wire is a LITERAL on purpose: `s.ToString()`'s own text leaks in the
// JSON serializer (measured: `bz_jser_to_string`, on the base too), and that
// leak would drown this row's own signal.
//
// It is RED on the base for the VALUE as well: without the fix the
// constructor never runs, so the explicit field is 0 and the sum is 0, not
// 800.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_deserialize_constructor_8080,
           the_construction_path_over_200_turns_is_leak_free) {
    JitResult r = runAotChecked(progWith(
        kIntervalLib,
        "    var sum := 0; "
        "    for var i in 0 ..< 200 do "
        "      using var d := new JsonDeserializer(\"{\\\"Lo\\\": 1, "
        "\\\"Hi\\\": 5}\"); "
        "      var back := Interval.Deserialize(d); "
        "      sum := sum + back.CachedLen(); "
        "    end for; "
        "    Console.WriteLine($\"{sum}\"); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n"));
}
