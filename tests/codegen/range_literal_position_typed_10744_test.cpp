// fix #10744 (§16.1, §5.1, v0.361): a range literal at a declared `Range<T>`
// location takes its `T` from the position.
//
// Spec, verbatim (§16.1, v0.361, "The element type of a range literal"): "A
// range literal ... takes its `T` from its **position** where the position
// supplies an integer type or `char`: a declared `Range<T>` location (`var r:
// Range<long> := 0..10;`, a `Range<T>` field, parameter or return, an
// argument at a `Range<T>` parameter) ... The literal is read as a `Range<T>`
// when every written endpoint converts to `T` under §5.1 — a constant by its
// value, any other endpoint by the conversion table — and each endpoint is
// then a `T`."
//
// Measured on the base r30-c1 @ 0bcaa6d38: the issue's `var r: Range<long> :=
// 0..10;` is refused with the §5.1 `Range<int>` -> `Range<long>` mismatch, as
// are the field initializer, the return and the argument spellings.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotOut;

namespace {

std::string outOf(const std::string& members, const std::string& body) {
    return runAotOut("module M; class C " + members +
                     " public static method Main(): int " + body +
                     " return 0; end Main; end C;");
}

}  // namespace

// The issue's own repro: `var r: Range<long> := 0..10;`.
BEZEL_TEST(range_literal_position_typed_10744,
           issue_10744_local_declared_range_long_spec_16_1) {
    BEZEL_EXPECT_EQ(outOf("",
        "  var r: Range<long> := 0..10; "
        "  var s: long := 0; "
        "  for var i in r do s := s + i; end for; "
        "  Console.WriteLine(s); "),
        "55");
}

// The field, parameter, return and argument spellings of §16.1's list.
BEZEL_TEST(range_literal_position_typed_10744,
           field_return_parameter_and_argument_positions_spec_16_1) {
    BEZEL_EXPECT_EQ(outOf(
        "private _r: Range<long> := 0..4; "
        "static method Make(): Range<long> return 1..3; end Make; "
        "static method Sum(r: Range<long>): long "
        "  var s: long := 0; "
        "  for var i in r do s := s + i; end for; "
        "  return s; "
        "end Sum; "
        "method FieldSum(): long return Sum(_r); end FieldSum; ",
        "  var c := new C(); "
        "  Console.WriteLine(Sum(0..4)); "
        "  Console.WriteLine(Sum(Make())); "
        "  Console.WriteLine(c.FieldSum()); "),
        "10\n6\n10");
}

// "a constant by its value, any other endpoint by the conversion table": a
// run-time `int`, a §7.4-narrowed `int?` (#9440) and a `uint` above 2^31 at a
// `Range<long>`, and an unsigned element type.
BEZEL_TEST(range_literal_position_typed_10744,
           non_constant_endpoints_by_conversion_table_spec_16_1) {
    BEZEL_EXPECT_EQ(outOf(
        "static method Sum(r: Range<long>): long "
        "  var s: long := 0; "
        "  for var i in r do s := s + i; end for; "
        "  return s; "
        "end Sum; ",
        "  var a: int := 3; "
        "  var r1: Range<long> := a..10; "
        "  Console.WriteLine(Sum(r1)); "
        "  var n: int? := 4; "
        "  if n <> null then "
        "    var r2: Range<long> := 0..n; "
        "    Console.WriteLine(Sum(r2)); "
        "  end; "
        "  var u: uint := 3000000000; "
        "  var r3: Range<long> := u..3000000002U; "
        "  Console.WriteLine(Sum(r3)); "
        "  var r4: Range<ulong> := 0..5; "
        "  var s4: ulong := 0; "
        "  for var i in r4 do s4 := s4 + i; end for; "
        "  Console.WriteLine(s4); "),
        "52\n10\n9000000003\n15");
}
