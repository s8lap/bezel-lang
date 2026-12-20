// Codegen / runtime — §30.15 / stdlib §6.9 / §22.3 (v0.363), issue #10850:
// a `ChannelSender<string>.Send` argument is the CALLER's string.
//
// stdlib §6.9 drops the ownership modifiers for a `string` element
// ("For sendable value-typed T, `string` and `Type`, the ownership modifiers
// drop out: ... `Send(item: T)`, `SendAsync(item: T): Task`"), so the caller keeps
// its value and may read it, or send it again, after the call. §30.15: "a
// channel never retains an item it did not accept".
//
// Pre-fix the send lowering handed the caller's own pointer to the runtime with
// no reference of the channel's, and the escape walk read the argument as an
// ESCAPE (the local's scope-end release never armed). So a send that FAULTED
// (ChannelFullException / ChannelClosedException) freed a string the caller
// still owned, a successful send of a by-value PARAMETER or a FIELD stored a
// pointer the channel did not own (an over-release when the channel later
// gave it back), and a parked SendAsync item disposed at the close freed the
// caller's local.
//
// The fix: for a NAMED argument the runtime takes a reference of the
// channel's OWN (bz_channel_sender_send's `borrowedStr` flag), a faulting send gives
// back only that one, and the escape walk arms the local's own release; a
// +1 producer argument keeps the pre-fix transfer. The RECEIVE half:
// `TryReceive(out r)` into a pre-declared `string` recipient is a
// TRANSFERRING out (the `Stack.TryPop` shape of #8268): the channel's reference
// moves into the recipient, whose scope-end release is armed, and the
// displaced value is released.
//
// Every row runs 200 iterations under runAotChecked (generated-code
// AddressSanitizer AND LeakSanitizer) and asserts the program's own stdout, so
// a use-after-free, an over-release abort or a leak each turn it red.

#include <string>

#include "support/aot_support.hpp"         // runAotChecked — the AOT oracle
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {
const char* kHead = R"BZL(module P;
import System;
import System.Threading;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  public fld: string := "";
)BZL";
const char* kMain = R"BZL(
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";
std::string program(const char* step) {
    return std::string(kHead) + step + kMain;
}
}  // namespace

// The issue's own repro (the second `Send(v)` raises ChannelFullException;
// the received item is the first send's), with the received item read as
// `r!.Length` and the local read after the fault. Pre-fix: heap-use-after-free
// (the faulting send freed `v`, which the buffered item and the local name).
// Sum over i of (1 + 2 * len(Mk(i))) = 200 + 2 * 690.
BEZEL_TEST(channel_send_string_borrow_10850,
           full_channel_send_leaves_callers_string_spec_30_15_issue_repro) {
    JitResult r = runAotChecked(program(R"BZL(
  static method Step(i: int): int
    var acc := 0;
    var ch := new Channel<string>(1);
    var v: string := Mk(i);
    var snd := ch.NewSender();
    snd.Send(v);
    try
      snd.Send(v);
    catch
      Exception => do acc := acc + 1; end
    end try;
    snd.Dispose();
    var r: string? := null;
    if ch.TryReceive(out r) then acc := acc + r!.Length; end if;
    return acc + v.Length;
  end Step;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1580\n"));
}

// A by-value PARAMETER and a FIELD, each sent successfully and then again on
// a FULL channel, and a LOCAL sent on a CLOSED channel and read after; the
// channel is disposed with the accepted items still buffered. Pre-fix:
// "refcount over-release" (the channel gave back references it never took)
// and a heap-use-after-free of the local.
BEZEL_TEST(channel_send_string_borrow_10850,
           parameter_field_and_local_keep_their_reference_spec_30_15_6_9) {
    JitResult r = runAotChecked(program(R"BZL(
  static method SendTwice(p: string): int
    var acc := 0;
    var ch := new Channel<string>(1);
    var snd := ch.NewSender();
    snd.Send(p);
    try snd.Send(p); catch Exception => do acc := acc + 1; end end try;
    snd.Dispose();
    ch.Dispose();
    return acc + p.Length;
  end SendTwice;
  static method Step(i: int): int
    var acc := 0;
    var o := new Program();
    o.fld := Mk(i);
    var ch := new Channel<string>(1);
    var snd := ch.NewSender();
    snd.Send(o.fld);
    try snd.Send(o.fld); catch Exception => do acc := acc + 1; end end try;
    snd.Dispose();
    ch.Dispose();
    var v := Mk(i);
    acc := acc + SendTwice(v);
    var ch2 := new Channel<string>(1);
    var snd2 := ch2.NewSender();
    ch2.Dispose();
    try snd2.Send(v); catch Exception => do acc := acc + 1; end end try;
    snd2.Dispose();
    return acc + o.fld.Length + v.Length;
  end Step;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // per iteration: 3 faults + p.Length + o.fld.Length + v.Length
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2670\n"));
}

// SendAsync on a FULL channel parks the item; disposing the channel closes it
// and disposes the parked item (stdlib §6.9: "the pending item is disposed by
// the channel"). That item is the CHANNEL's reference, not the caller's: the
// local is read after. Pre-fix: "refcount over-release".
BEZEL_TEST(channel_send_string_borrow_10850,
           parked_send_async_item_is_the_channels_reference_spec_30_15) {
    JitResult r = runAotChecked(program(R"BZL(
  static method Step(i: int): int
    var ch := new Channel<string>(1);
    var snd := ch.NewSender();
    var v: string := Mk(i);
    snd.Send(v);
    var t := snd.SendAsync(v);
    snd.Dispose();
    ch.Dispose();
    t.Dispose();
    return v.Length;
  end Step;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("690\n"));
}

// TryReceive into a PRE-DECLARED recipient, in a loop: each received item
// carries the channel's reference into the recipient, the displaced one is
// released, and the last one at the recipient's scope end; the empty-channel
// call leaves the recipient null (stdlib §1 shape (a): the false path
// "assigns null"). Pre-fix: every received string leaked (14582 B / 800
// allocations over 200 iterations).
BEZEL_TEST(channel_send_string_borrow_10850,
           try_receive_moves_the_channels_reference_into_the_recipient_spec_22_3) {
    JitResult r = runAotChecked(program(R"BZL(
  static method Step(i: int): int
    var acc := 0;
    var ch := new Channel<string>();
    var v: string := Mk(i);
    var snd := ch.NewSender();
    snd.Send(v);
    snd.Send(Mk(i + 1));
    snd.Send(v);
    snd.Dispose();
    var r: string? := null;
    while ch.TryReceive(out r) do acc := acc + r!.Length; end while;
    if r = null then acc := acc + 1; end if;
    return acc + v.Length;
  end Step;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2962\n"));
}
