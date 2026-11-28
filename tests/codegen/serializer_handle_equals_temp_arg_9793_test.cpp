// Issue #9793 — `Equals(x)` on a serializer / deserializer handle:
//  (1) a FRESH owned handle temporary passed as the argument
//      (`d.Equals(new BinarySerializer())`) leaked (144 B per call under ASan);
//  (2) `JsonSerializer.Equals(5)` / `.GetHashCode()` drew a #3079 "failed to
//      lower" warning while the three sibling handles answered.
//
// SPEC.  Language spec §8.1 (v0.360): every type's universal
// `Equals(other: Object?)`; a value-typed argument is boxed (§8.6) and, with no
// override, compares unequal (§8.3 class row: reference identity; §8.4 a fresh
// box compares unequal to every other argument), so `Equals(5)` is `False` on
// every handle.  Stdlib §2.15 declares `JsonSerializer` with `ToString` only, so
// its `Equals` / `GetHashCode` are the Object defaults like the siblings'.
// §28.3.11 / §28.9: a fresh owned temporary used only by a borrowing operation
// is disposed at the end of the full expression; the comparison stores nothing.

#include "support/aot_support.hpp"  // runAotChecked
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

std::string prog(const std::string& body) {
    return "module P; import System.Serialization; public class Program "
           "public static method Main(): int " + body +
           " return 0; end Main; end Program;";
}

std::string loop(const std::string& decl, const std::string& arg) {
    return prog("  var i := 0; var n := 0; while i < 200 do "
                "    using var d := " + decl + "; "
                "    if not d.Equals(" + arg + ") then n := n + 1; end; "
                "    i := i + 1; end; Console.WriteLine(n); ");
}

}  // namespace

BEZEL_TEST(serializer_handle_equals_temp_arg_9793, binary_serializer_equals_temp_handle_200_9793) {
    auto r = runAotChecked(loop("new BinarySerializer()", "new BinarySerializer()"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

BEZEL_TEST(serializer_handle_equals_temp_arg_9793, json_serializer_equals_temp_handle_200_9793) {
    auto r = runAotChecked(loop("new JsonSerializer()", "new JsonSerializer()"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

BEZEL_TEST(serializer_handle_equals_temp_arg_9793, json_deserializer_equals_temp_handle_200_9793) {
    auto r = runAotChecked(loop("new JsonDeserializer(\"2\")", "new JsonDeserializer(\"2\")"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

BEZEL_TEST(serializer_handle_equals_temp_arg_9793, binary_deserializer_equals_temp_handle_200_9793) {
    auto r = runAotChecked(prog(
        "  var bytes := new Array<byte>(1); "
        "  var i := 0; var n := 0; while i < 200 do "
        "    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan()); "
        "    if not d.Equals(new BinarySerializer()) then n := n + 1; end; "
        "    i := i + 1; end; Console.WriteLine(n); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// JsonSerializer: Equals(5) is False with no warning, GetHashCode is the
// stable identity hash, Equals(self) is True, ToString stays the declared one.
BEZEL_TEST(serializer_handle_equals_temp_arg_9793, json_serializer_equals_value_and_hash_9793) {
    auto r = runAotChecked(prog(
        "  using var d := new JsonSerializer(); using var e := new JsonSerializer(); "
        "  Console.WriteLine(d.Equals(5)); Console.WriteLine(d.Equals(d)); "
        "  Console.WriteLine(d.Equals(e)); "
        "  Console.WriteLine(d.GetHashCode() = d.GetHashCode()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\nTrue\nFalse\nTrue\n");
}

// Control (base-green): the BinarySerializer sibling already answers Equals(5).
BEZEL_TEST(serializer_handle_equals_temp_arg_9793, binary_serializer_equals_value_control_9793) {
    auto r = runAotChecked(prog(
        "  using var d := new BinarySerializer(); "
        "  Console.WriteLine(d.Equals(5)); Console.WriteLine(d.Equals(d)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\nTrue\n");
}
