// fix-forward #10512 (§8.1 / §8.3 / §9.2 / §14.2, v0.361): the `Equals` a
// record listing `IEquatable<Self>` resolves to is the member that FILLS the
// `Object` slot, and the argument that reaches it reaches the SLOT.
//
// THE REGRESSION. fix #10512 taught `substituteMemberType` to substitute a
// member INHERITED from a generic INTERFACE through the interface chain, so
// `IEquatable<T>.Equals(other: T)` became `Equals(other: Pt)` at the receiver
// `p: Pt` (`record Pt(X: int, Y: int): IEquatable<Pt>;`). That is the right
// member SIGNATURE — but the member the CALL reaches is the record's own
// member filling the `Object` slot (§9.2: "the one member that fills the
// kind's `Object` slot"; §14.2: an interface member at that signature "is
// satisfied by the kind's own member for that slot, declared or generated"),
// whose parameter is the slot's universal one (§8.1: `Equals(other: Object?)`).
// With the value-typed parameter in place, the §3/§5.1 rule ("an `Object` does
// not implicitly convert to a value type") refused the call:
//
//     the argument `other` to call to `Equals` has type `Object` which has
//     no implicit conversion to the value type (§3, §5.1)
//
// MEASURED on r30-c1 (the base this fix-forward sits on): this program
// compiles, runs and prints 800. MEASURED on the #10512 tip (d3a493052): the
// same program is a compile error.
//
// THE RULE. §8.3: "To §22.6 the member is one candidate, applicable at every
// argument"; "Through the slot an argument that is not a `C`, `null` included,
// compares unequal without the body running, so a `C?`- or `Object?`-typed
// argument reaches the member the same way". So the `Object`-typed argument
// REACHES the slot and compares by the slot's rule — the argument is not
// converted to the record's own type. The UNLISTED record's own slot member
// has always admitted every argument shape this row uses (MEASURED on r30-c1:
// `p.Equals(o)`, `p.Equals(5)`, `p.Equals(otherRecord)` and `p.Equals(null)`
// all compile, and answer false where the values differ), and the LISTED
// record answers exactly as the unlisted one does.
//
// ORACLE. runAot (the strict AOT oracle). The program LOOPS (200 iterations —
// the issue's own loop), so a per-call leak cannot hide under the noise, and
// the row asserts the program's own stdout and its exit code. Both the `.`
// and the `?.` spelling are in the program: `?.` reaches the same member
// through `substituteNullCondMemberType`, and the neighbouring row
// `codegen_nullcond_member_synthesized_equals_record_5096.
// object_argument_boxed_equal_record_spec_8_1_8_6_9_1` pins that spelling.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's shape, in the loop the issue's own repro uses: a record that
// LISTS `IEquatable<Self>`, an `Object`-typed argument holding a boxed
// record of the SAME value (equal), one holding a boxed record of a
// DIFFERENT value (unequal), and the `?.` spelling of both.
const char* kProgram =
    "module M; "
    "record Pt(X: int, Y: int): IEquatable<Pt>; "
    "class App "
    "  public static method Main(): int "
    "    var hits := 0; "
    "    for var i in 0..<200 do "
    "      var p := new Pt(1, 2); "
    "      var o: Object := new Pt(1, 2); "
    "      var o2: Object := new Pt(1, 3); "
    "      if p.Equals(o) then hits := hits + 1; end if; "
    "      if not p.Equals(o2) then hits := hits + 1; end if; "
    "      var np: Pt? := new Pt(1, 2); "
    "      if np?.Equals(o) ?? false then hits := hits + 1; end if; "
    "      if not (np?.Equals(o2) ?? true) then hits := hits + 1; end if; "
    "    end for; "
    "    Console.WriteLine(hits.ToString()); "
    "    return 0; "
    "  end Main; "
    "end App;";

}  // namespace

// The Object-argument shape: the call COMPILES (the Object slot's member is
// applicable at every argument, §8.3) and the boxed record answers by the
// slot's rule — equal to the receiver's value, unequal to a different one.
BEZEL_TEST(record_iequatable_object_slot_equals_10512,
           object_argument_reaches_the_object_slot_spec_8_3_9_2) {
    JitResult r = runAot(kProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations x 4 observations (the `.` spelling's equal / unequal
    // pair and the `?.` spelling's equal / unequal pair).
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
}
