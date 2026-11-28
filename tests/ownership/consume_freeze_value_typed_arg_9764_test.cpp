// Regression test for issue #9764 -- the consume-site freeze (§28.3.9, v0.360)
// rooted a VALUE-TYPED construction argument as a borrow of the local it was
// read from, so consuming that local while the constructed value was live was
// rejected. The rejection was FALSE.
//
// THE DEFECT (MEASURED on the base r30-c1 @ 5206d7819, `bezelc`):
//
//   var lg := new Disp(k);
//   var src := new Disp(5);
//   var w0 := IB.HasI(src.N, lg);      // choice IB HasI(i: int, log: Disp)
//   var x := Sink.Take(move src);
//
//   cannot consume `src` here: the borrow held by `w0` is still live -- its
//   later use would read freed memory (consume-site freeze, §28.3/§28.7/
//   §30.14 v0.180)
//
// The record spellings (`new RI(src.N, lg)`, `new Box<int>(src.N, lg)`,
// `new RL(lg, new P(src.N, 2))`, a borrow-holding choice nested in a record,
// a value-like choice argument) were rejected the same way.
//
// THE SPEC. §28.3.9 (v0.360): "a value-typed argument read from it, `Add(x.Id,
// move x)`, is no borrow and is unaffected"; §35.4 / §9.7 / §3.6: a value of
// a type that holds borrows "counts as a live local borrow of every HELD
// borrow's source", and `i: int` / `Q: P` / `V: int` hold none. The only held
// borrow in these programs is `lg`, whose source is not consumed.
//
// WHAT STAYS REJECTED. Only an argument whose static type is PROVEN to hold
// no borrow is skipped. A class-typed argument (`src`, a `src.Inner` field
// read) and anything nested that does hold a borrow still freezes its source;
// the two controls below pin the two plausible over-broad fixes (skip every
// argument; skip every choice payload). The remaining reject shapes are corpus
// candidates.
//
// ORACLE. `runAotChecked`: the real AOT path with the AddressSanitizer pass
// and LeakSanitizer. Every program LOOPS 200 times and prints the data it read
// after the owner was consumed, so a leak or use-after-free cannot hide.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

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

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

void expectFrozen(const JitResult& r, const char* holder) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot consume `src` here"));
    const std::string needle = std::string("borrow held by `") + holder + "`";
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, needle.c_str()));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "consume-site freeze"));
}

// The shared declarations; `Step` is supplied per row.
const std::string kPrelude = R"BZL(
module M;
import System;
class Disp
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Disp;
class Holder
  public N: int;
  public owned Inner: Disp;
  public constructor(n: int) N := n; Inner := new Disp(n); end constructor;
end Holder;
class Sink
  public static method Take(owned d: Disp): int
    var n := d.N;
    return n;
  end Take;
  public static method TakeH(owned h: Holder): int
    var n := h.N;
    return n;
  end TakeH;
end Sink;
record P(X: int, Y: int);
record RL(Log: Disp, Q: P);
record RI(V: int, Log: Disp);
record RD(D: Disp, Log: Disp);
record Box<T>(V: T, Log: Disp);
record RC(C: IB);
record RV(C: VL, Log: Disp);
choice IB HasI(i: int, log: Disp), NoI; end IB;
choice IBD HasD(i: int, d: Disp), NoD; end IBD;
choice VL A(i: int), B; end VL;
class Program
  static method Step(k: int): int
)BZL";

const std::string kMain = R"BZL(
  end Step;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do t := t + Program.Step(i); end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
)BZL";

std::string program(const std::string& step) {
    return kPrelude + step + kMain;
}

}  // namespace

// ROW 1 -- the issue's literal repro: an `int` payload read from `src`, the borrow-holding payload is `lg`.
// RED on the base (the freeze rejects it, so the program never runs).
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           choice_int_payload_read_from_consumed_local_is_admitted) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var w0 := IB.HasI(src.N, lg);
    var x := Sink.Take(move src);
    return x + (case w0 of HasI(i, l) => i + l.N, NoI => 0);
)BZL";
    expectClean(runAotChecked(program(step)), "21900\n");
}

// ROW 2 -- the issue's record form: `new RL(lg, new P(src.N, 2))`, a value-record argument built from `src.N`.
// RED on the base (the freeze rejects it, so the program never runs).
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           nested_value_record_argument_is_admitted) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var r0 := new RL(lg, new P(src.N, 2));
    var x := Sink.Take(move src);
    return x + r0.Q.X + r0.Log.N;
)BZL";
    expectClean(runAotChecked(program(step)), "21900\n");
}

// ROW 3 -- a plain record with an `int` field: `new RI(src.N, lg)`. (A SECOND rooting site, `borrowSourceForExpr` Shape 2, rooted this one too.)
// RED on the base (the freeze rejects it, so the program never runs).
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           record_int_field_argument_is_admitted) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var r0 := new RI(src.N, lg);
    var x := Sink.Take(move src);
    return x + r0.V + r0.Log.N;
)BZL";
    expectClean(runAotChecked(program(step)), "21900\n");
}

// ROW 4 -- a generic record at `T = int`: `new Box<int>(src.N, lg)`, read at its instantiation (§3.6 rule 2).
// RED on the base (the freeze rejects it, so the program never runs).
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           generic_record_instantiated_over_int_is_admitted) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var r0 := new Box<int>(src.N, lg);
    var x := Sink.Take(move src);
    return x + r0.V + r0.Log.N;
)BZL";
    expectClean(runAotChecked(program(step)), "21900\n");
}

// ROW 5 -- a record holding a borrow-holding choice: `new RC(IB.HasI(src.N, lg))`; the nested choice's `int` payload is no borrow of `src`.
// RED on the base (the freeze rejects it, so the program never runs).
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           borrow_holding_choice_in_record_value_payload_is_admitted) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var r0 := new RC(IB.HasI(src.N, lg));
    var x := Sink.Take(move src);
    return x + (case r0.C of HasI(i, l) => i + l.N, NoI => 0);
)BZL";
    expectClean(runAotChecked(program(step)), "21900\n");
}

// ROW 6 -- a value-like choice argument: `new RV(VL.A(src.N), lg)`.
// RED on the base (the freeze rejects it, so the program never runs).
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           value_like_choice_argument_is_admitted) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var r0 := new RV(VL.A(src.N), lg);
    var x := Sink.Take(move src);
    return x + (case r0.C of A(i) => i, B => 0) + r0.Log.N;
)BZL";
    expectClean(runAotChecked(program(step)), "21900\n");
}

// CONTROL 1 -- a class-typed argument read from `src` (`src.Inner`, an `owned` field) IS a borrow of `src`: still rejected. Red under an "skip every construction argument" fix.
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           class_typed_field_read_argument_still_freezes_its_source) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Holder(5);
    var r0 := new RD(src.Inner, lg);
    var x := Sink.TakeH(move src);
    return x + r0.D.N + r0.Log.N;
)BZL";
    expectFrozen(runAot(program(step)), "r0");
}

// CONTROL 2 -- `IBD.HasD(src.N, src)`: the `int` payload is skipped but the class payload `src` is a borrow: still rejected. Red under a "skip every choice payload" fix.
BEZEL_TEST(consume_freeze_value_typed_arg_9764,
           choice_payload_naming_the_consumed_local_still_freezes) {
    const std::string step = R"BZL(
    var lg := new Disp(k);
    var src := new Disp(5);
    var w0 := IBD.HasD(src.N, src);
    var x := Sink.Take(move src);
    return x + (case w0 of HasD(i, d) => i + d.N, NoD => 0);
)BZL";
    expectFrozen(runAot(program(step)), "w0");
}
