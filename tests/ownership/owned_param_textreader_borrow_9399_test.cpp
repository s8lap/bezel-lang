// fix #9399 (§28.3 K1.5, K7 / K7.3, §28.8; stdlib §7.4; v0.360): a read of a
// borrowed built-in `TextReader` — a PROPERTY read, a METHOD result, an INDEXER
// read, or an `(if c then A else B)` of two borrows — is a borrow, so passing
// it to an `owned TextReader` parameter is the §28.8 owned-sink error ("a
// borrow cannot be passed where an `owned` value is required"): the sink takes
// responsibility for disposing the value while its real owner disposes it too.
//
// THE DEFECT. The declaration-less built-in `TextReader` (stdlib §7.4:
// "User code may derive from TextReader", so it is a heap CLASS) was missing
// from `common::isBorrowBearingBuiltinClassHead`, the set the owned-sink
// borrow classifier's type gate (`MethodOwnership::isBorrowableOwnedSinkType`)
// and the K7.3 mixed-meet gate (`isArrayOrClassOrInterfaceForMeet`) consult.
// A user class (`Widget`) twin of every shape below was rejected; the
// `TextReader` spelling compiled clean. Once the #9304 fix makes an `owned
// TextReader` parameter dispose its argument, that is a heap-use-after-free
// (the issue's measured ASan report); on this base the callee does not yet
// dispose, so the compile-time acceptance is the observable defect.
//
// The `(if c then A else B)` shape ALSO needed the owned-argument catch-all
// (`checkOwnedArgOtherBorrow`) to route a conditional whose every value arm is
// a borrow (§28.3 K7: borrowed ⊓ borrowed is borrowed) through the §28.8
// classifier; the user-class twin of that shape was accepted too (#9384).
//
// FAIL-WITHOUT / PASS-WITH. Every row is RED on the base (the program
// compiled). The legal controls (a fresh `new R()`, a `move` of an owned local,
// an `owned TextReader`-returning call) and the K7.3 mixed arms live in the
// corpus candidates named in the handback.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

const char* kNeedle =
    "a borrow cannot be passed where an `owned` value is required";

// `R` is the user subclass of the built-in reader; `H` OWNS its reader and
// lends it through a property (`P`), a method (`G`); `Take` is the owned sink.
const std::string kPrelude = R"BZL(
module P;
public class R : TextReader
  public override method Read(): int
    return -1;
  end Read;
  public override method ReadLine(): string?
    return "r";
  end ReadLine;
end R;
public class H
  public owned f: TextReader;
  public constructor()
    f := new R();
  end constructor;
  public property P: TextReader => f;
  public method G(): TextReader => f;
end H;
)BZL";

void expectRejected(const std::string& body) {
    auto r = runAot(kPrelude + R"BZL(
public class Program
  static method Take(owned r: TextReader): int
    return 1;
  end Take;
  public static method Main(): int
    var t := 0;
)BZL" + body + R"BZL(
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNeedle));
}

}  // namespace

// The issue's repro, verbatim: `Take(h.P)` over a property read. REJECTED.
BEZEL_TEST(owned_param_textreader_borrow_9399,
           property_read_rejected_28_8) {
    expectRejected(R"BZL(
    for var i in 0 ..< 200 do
      using var h := new H();
      t := t + Take(h.P);
    end;
)BZL");
}

// A method result (§28.3 K1.5 "Calls lend by default"): `Take(h.G())`. REJECTED.
BEZEL_TEST(owned_param_textreader_borrow_9399,
           method_result_rejected_28_8) {
    expectRejected(R"BZL(
    for var i in 0 ..< 200 do
      using var h := new H();
      t := t + Take(h.G());
    end;
)BZL");
}

// An indexer read of an `Array<TextReader>` (§28.3 K1.5: an indexer read is a
// borrow): `Take(arr[0])`. REJECTED.
BEZEL_TEST(owned_param_textreader_borrow_9399,
           indexer_read_rejected_28_8) {
    expectRejected(R"BZL(
    for var i in 0 ..< 200 do
      using var h := new H();
      var arr := new Array<TextReader>(1);
      arr[0] := h.f;
      t := t + Take(arr[0]);
    end;
)BZL");
}

// An `(if c then A else B)` of two borrows (§28.3 K7: borrowed ⊓ borrowed is
// borrowed): `Take((if i > 3 then h.f else h.P))`. REJECTED.
BEZEL_TEST(owned_param_textreader_borrow_9399,
           conditional_of_borrows_rejected_28_8) {
    expectRejected(R"BZL(
    for var i in 0 ..< 200 do
      using var h := new H();
      t := t + Take((if i > 3 then h.f else h.P));
    end;
)BZL");
}

// The K7.3 mixed pair (an owned arm and a borrow arm) of the built-in reader
// is refused by the mixed-meet rule, as its user-class twin is — the same
// `TextReader` head gate (`isArrayOrClassOrInterfaceForMeet`).
BEZEL_TEST(owned_param_textreader_borrow_9399,
           conditional_mixed_arms_rejected_k7_3) {
    auto r = runAot(kPrelude + R"BZL(
public class Program
  static method Take(owned r: TextReader): int
    return 1;
  end Take;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new H();
      t := t + Take((if i > 3 then h.f else new R()));
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the arms of this if/case expression mix an owned value with a borrow"));
}
