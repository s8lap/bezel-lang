// Regression tests for issue #10032 -- a `GetEnumerator` that DECLARES a
// CONCRETE enumerator class (`public method GetEnumerator(): owned Mid`) over
// a generic ancestor (`Mid: AbsG<long>`) read the inherited `MoveNext` /
// `Current` at the ERASED template: the element read as `0` with exit 0 and
// no diagnostic.
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 (v0.363): a member
// inherited from a generic base runs at the bindings the subclass's base
// clause fixes (`Mid: AbsG<long>` fixes `T := long`), so the inherited
// `Current` is a `long` there, not the erased template's placeholder.
// Spec §29.2 / stdlib §5: the enumerator's `Current` is what the consumer
// reads.
//
// THE DEFECT. `lowerIEnumerableFor` has two arms for the enumerator class.
// The arm for a declared `IEnumerator<T>` return type builds the CHECKED
// enumerator set, whose arms read the class's closed ancestor bindings
// (`enumeratorGenericArmFns`, #9907 / #10005 / #10076). The arm for a
// DECLARED CONCRETE class (`owned Mid`) had no such reader: it drove
// `MoveNext` / `Current` with `emitMethodCall`, which has no receiver type
// and so cannot know what `Mid` closes; with an empty `subst_` it
// takes the ERASED template (`T -> i32`). The erased body GEPs the ERASED
// layout's offsets, so on the specialized object the erased `Current` read
// the PADDING before `_t` (deterministically 0 from `calloc`) and the erased
// `MoveNext` wrote its counter over the low half of `_t`.
//
// MEASURED on the base arm (r30-c1): the loop printed `0` where
// `10000000000` is expected, exit 0, no diagnostic. The ordinary call path
// was already right (`mid.Current()` reads `5000000000`), so the defect is
// the for-in arm's.
//
// ROWS
//   Row 1 -- the ISSUE'S OWN REPRO: `Current(): T` on `AbsG<T>`,
//            `Mid: AbsG<long>`, `GetEnumerator(): owned Mid`, 200x (the leak
//            loop), on the plain AOT oracle.
//   Row 2 -- the `T = string` TWIN, under the ASan/LSan net
//            (`runAotChecked`): a `string` element is a REFERENCE, so the
//            erased template's i32 placeholder is not even the right width.

//
// §29.1, v0.387 (#11626): a `for` takes only a source that implements
// `IEnumerable<T>`, and §11.2 makes `GetEnumerator` return exactly
// `IEnumerator<T>` there, so `Src` declares both. `owned Mid` stood there
// before; no `for` can reach that form any more.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated -- the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The ISSUE'S OWN REPRO, verbatim from #10032, with the 200x loop the leak
// check needs: every round must read the element at the class's closed
// ancestor bindings (`T := long`), so every round's sum is 10000000000.
void expectClean(const std::string& program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The same shape under the ASan/LSan net: the enumerators allocate, so the
// row also pins that the driven `Current` leaks nothing.
void expectCleanChecked(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The expected stdout of a 200-round run: the element value, once per round.
std::string rounds(const std::string& value) {
    std::string out;
    for (int i = 0; i < 200; ++i) out += value;
    out += '\n';
    return out;
}

// The enumerator's shape: a generic ancestor with a `T`-typed `Current` and
// a non-generic leaf that closes the ancestor's parameter.
std::string absGAndMid(const std::string& elemType,
                       const std::string& value) {
    return R"BZL(
module Conf;
public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;
public class Mid: AbsG<)BZL" + elemType + R"BZL(>
  public constructor(t: )BZL" + elemType + R"BZL() base(t); end constructor;
end Mid;
public class Src: IEnumerable<)BZL" + elemType + R"BZL(>
  public method GetEnumerator(): owned IEnumerator<)BZL" + elemType + R"BZL(>
    return new Mid()BZL" + value + R"BZL();
  end GetEnumerator;
end Src;
)BZL";
}

}  // namespace

// The issue's repro, 200x with the sum checked each round.
BEZEL_TEST(concrete_getenumerator_generic_ancestor_10032,
           non_virtual_t_typed_current_on_generic_ancestor_200x) {
    expectClean(absGAndMid("long", "5000000000L") + R"BZL(
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var n: long := 0;
      for var x in d do n := n + x; end for;
      line := line + n.ToString() + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("10000000000 "));
}

// The `T = string` twin: the same declaration, a REFERENCE element type, so
// the erased template's placeholder is not even the right width. Under the
// ASan/LSan net the driven `Current` must leak nothing either.
BEZEL_TEST(concrete_getenumerator_generic_ancestor_10032,
           t_typed_current_on_generic_ancestor_string_200x) {
    expectCleanChecked(absGAndMid("string", "\"mm\"") + R"BZL(
public class Program
  public static method Main()
    var line := "";
    for var r in 0..<200 do
      using var d := new Src();
      var last := "";
      for var x in d do last := x; end for;
      line := line + last + " ";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
)BZL",
        rounds("mm "));
}
