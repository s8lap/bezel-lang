// Issue #9782 — `BinarySerializer.Equals(x)` / `.GetHashCode()` were REFUSED
// by sema ("no member `Equals` on `BinarySerializer`") although the three
// sibling handles admit them.
//
// SPEC.  Language spec §8.1 / §8.3 (v0.360): every class inherits Object's
// `Equals` (reference identity) and `GetHashCode` (identity hash).  Stdlib
// §2.15 declares `BinarySerializer` as an ordinary class with no override.
// The #9572 undeclared-member gate must keep refusing a genuinely unknown
// member.

#include "support/aot_result_asserts.hpp"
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

}  // namespace

// Same handle equal, different handle not, hash stable; 200 iterations.
BEZEL_TEST(serializer_handle_object_contract_9782, binary_serializer_equals_gethashcode_local_9782) {
    auto r = runAotChecked(prog(
        "  var i := 0; var ok := 0; while i < 200 do "
        "  using var d := new BinarySerializer(); using var d2 := new BinarySerializer(); "
        "  if d.Equals(d) and not d.Equals(d2) and d.GetHashCode() = d.GetHashCode() then ok := ok + 1; end; "
        "  i := i + 1; end; Console.WriteLine(ok); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// Direct spelling: the call is the argument of WriteLine, no bound local.
BEZEL_TEST(serializer_handle_object_contract_9782, binary_serializer_equals_direct_arg_9782) {
    auto r = runAotChecked(prog(
        "  using var d := new BinarySerializer(); using var e := new BinarySerializer(); "
        "  Console.WriteLine(d.Equals(e)); Console.WriteLine(e.GetHashCode() = e.GetHashCode()); "
        "  Console.WriteLine(d.Equals(d)); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\nTrue\nTrue\n");
}

// Not over-admitted: an undeclared member is still refused.
BEZEL_TEST(serializer_handle_object_contract_9782, binary_serializer_unknown_member_still_refused_9782) {
    auto r = runAotChecked(prog(
        "  using var d := new BinarySerializer(); d.Frobnicate(); "));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
}
