// fix #1604 (§30.15, v0.368): "items remain exactly-once". Disposing a
// `Channel<T>.Receive()` task gives back an item nobody received; an item that
// an `await` or a `.Result` read has received stays received. Before the fix the
// disposal of a value-typed `Receive` task always gave its item back, so
// `using var t := ch.Receive(); var a := await t;` delivered it twice, and an
// item nobody read was lost when its task was anything but such a local.
//
// Each row calls `Step` 200 times. An item that stays in the channel after it
// was received adds 1000 per call to the printed sum.

#include <string>

#include "support/Diagnostic.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& elem, const std::string& helpers,
                    const std::string& body, const std::string& types = "") {
    return R"BZL(module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
)BZL" + types + R"BZL(public class C
)BZL" + helpers + R"BZL(  static async method Step(i: int): Task<int>
    using var ch := new Channel<)BZL" + elem + R"BZL(>();
    using var tx := ch.NewSender();
    var n := 0;
)BZL" + body + R"BZL(    return n + 1000 * ch.Count;
  end Step;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<200 do t := t + await Step(i); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

void printsWithoutLeak(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

}  // namespace

// Base: 219900 (each item is still in the channel after its receive).
BEZEL_TEST(channel_receive_exactly_once_1604, awaited_int_is_not_given_back) {
    printsWithoutLeak(runAotChecked(program("int", "", R"BZL(    tx.Send(i);
    do
      using var t := ch.Receive();
      n := await t;
    end;
)BZL")), "19900\n");
}

// The item's string is released once: by the task, after the reader took a
// reference of its own (§30.3). Base: 201090.
BEZEL_TEST(channel_receive_exactly_once_1604, awaited_string_is_not_given_back) {
    printsWithoutLeak(runAotChecked(program("string", "", R"BZL(    tx.Send($"abc{i}");
    var s := "";
    do
      using var t := ch.Receive();
      s := await t;
    end;
    n := s.Length;
)BZL")), "1090\n");
}

// `.Result` receives as `await` does. Base: 219900.
BEZEL_TEST(channel_receive_exactly_once_1604, result_read_is_not_given_back) {
    printsWithoutLeak(runAotChecked(program("int", R"BZL(  static method Read(t: Task<int>): int => t.Result;
)BZL", R"BZL(    tx.Send(i);
    do
      using var t := ch.Receive();
      n := Read(t);
    end;
)BZL")), "19900\n");
}

// `Task.WhenAll<T>` reads the results of its inputs. Base: 219900.
BEZEL_TEST(channel_receive_exactly_once_1604, when_all_input_is_not_given_back) {
    const JitResult r = runAotChecked(program("int", "", R"BZL(    tx.Send(i);
    do
      using var t := ch.Receive();
      using var ts := new Array<Task<int>>();
      ts.Add(t);
      using var all := Task.WhenAll(ts);
      var rs := await all;
      n := rs[0];
    end;
)BZL"));
    // The aggregate's array leaks, with or without a channel, so only the
    // value is checked.
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, 6), "19900\n");
}

// An aggregate over an aggregate: reading the outer result reads the items.
// Base: 2 items per call stay in the channel.
BEZEL_TEST(channel_receive_exactly_once_1604, nested_when_all_is_a_read) {
    const JitResult r = runAotChecked(program("int", "", R"BZL(    tx.Send(i); tx.Send(1);
    do
      using var a := ch.Receive();
      using var b := ch.Receive();
      using var ts := new Array<Task<int>>();
      ts.Add(a); ts.Add(b);
      using var inner := Task.WhenAll(ts);
      using var tss := new Array<Task<Array<int>>>();
      tss.Add(inner);
      using var outer := Task.WhenAll(tss);
      var rs := await outer;
      n := rs[0][0] + rs[0][1];
    end;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, 6), "20100\n");
}

// Control 1 (right on the base): a `WhenAll` that faults hands no result to
// anybody, so the items of the inputs that succeeded go back. Red when the copy
// that the aggregate takes of an input's result counts as a read.
BEZEL_TEST(channel_receive_exactly_once_1604, faulted_when_all_gives_the_items_back) {
    printsWithoutLeak(runAotChecked(program("int", "", R"BZL(    tx.Send(1); tx.Send(2); tx.Send(3);
    ch.Close();
    do
      using var a := ch.Receive();
      using var b := ch.Receive();
      using var c := ch.Receive();
      using var d := ch.Receive();
      using var ts := new Array<Task<int>>();
      ts.Add(a); ts.Add(b); ts.Add(c); ts.Add(d);
      using var all := Task.WhenAll(ts);
      try var rs := await all; catch ChannelClosedException => n := 1; end;
    end;
    for var k in 0..<3 do n := n * 10 + await ch.Receive(); end;
)BZL")), "224600\n");
}

// Control 2 (right on the base): nobody awaits the aggregate. Red as control 1
// is, and when a `WhenAll` counts as a read once it has succeeded.
BEZEL_TEST(channel_receive_exactly_once_1604, unread_when_all_gives_the_items_back) {
    const JitResult r = runAotChecked(program("int", "", R"BZL(    tx.Send(1); tx.Send(2);
    do
      using var a := ch.Receive();
      using var b := ch.Receive();
      using var ts := new Array<Task<int>>();
      ts.Add(a); ts.Add(b);
      using var all := Task.WhenAll(ts);
    end;
    n := await ch.Receive() * 10 + await ch.Receive();
)BZL"));
    // The aggregate's array leaks, with or without a channel (#11063).
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, 5), "2400\n");
}

// Control 3 (right on the base): an `await` at type `Task` yields no value
// (§30.3), so it receives nothing and the item goes back. Red when such an
// `await` counts as a read. An `await t;` at type `Task<T>` does read: its result
// is produced and "silently discarded" (§21.9).
BEZEL_TEST(channel_receive_exactly_once_1604, await_at_type_task_is_not_a_read) {
    printsWithoutLeak(runAotChecked(program("int", "", R"BZL(    tx.Send(i);
    do
      using var t: Task := ch.Receive();
      await t;
    end;
    n := (if ch.Count = 1 then await ch.Receive() else 1000);
)BZL")), "19900\n");
}

// Control 4 (right on the base): the same with a class item, whose task the
// callee only knows as a `Task`. When that `await` counts as a read, the item is
// lost and leaks.
BEZEL_TEST(channel_receive_exactly_once_1604, await_of_a_class_item_at_type_task_is_not_a_read) {
    printsWithoutLeak(runAotChecked(program("Item",
        R"BZL(  static async method Settled(t: Task): Task await t; end Settled;
)BZL", R"BZL(    tx.Send(new Item(i));
    do
      using var t := ch.Receive();
      await Settled(t);
    end;
    if ch.Count = 0 then return 1000; end;
    using var x := await ch.Receive();
    n := x.N;
)BZL", R"BZL(public sealed class Item
  public property N: int;
  public constructor(n: int) N := n; end;
  destructor N := 0; end;
end Item;
)BZL")), "19900\n");
}

// One input settles and is disposed while the aggregate, which nobody awaits,
// still waits for the other. Its item goes back at once. Base: the aggregate's
// last step locks the freed input and hangs, with or without a channel.
BEZEL_TEST(channel_receive_exactly_once_1604, input_disposed_before_the_when_all_settles) {
    const JitResult r = runAotChecked(program("int", R"BZL(  static async method Late(): Task<int>
    await Task.Delay(3);
    return 7;
  end Late;
)BZL", R"BZL(    tx.Send(4);
    do
      using var a := ch.Receive();
      using var b := Late();
      using var ts := new Array<Task<int>>();
      ts.Add(a); ts.Add(b);
      using var all := Task.WhenAll(ts);
    end;
    if ch.Count = 1 then n := await ch.Receive(); end;
    await Task.Delay(6);
)BZL"));
    // The aggregate's array leaks, with or without a channel (#11063).
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, 4), "800\n");
}

// The task gives its unread item back whoever holds it: here a local that a
// helper's result initializes, an explicit `Dispose`, and a temporary that was
// only waited for. Base: the first `Receive` waits for ever, the items are lost.
BEZEL_TEST(channel_receive_exactly_once_1604, unread_item_goes_back_from_any_owner) {
    printsWithoutLeak(runAotChecked(program("int", R"BZL(  static method Get(ch: Channel<int>): Task<int> => ch.Receive();
  static method Drop(ch: Channel<int>)
    using var a := Get(ch);
    var b := ch.Receive();
    b.Dispose();
    ch.Receive().Wait();
  end Drop;
)BZL", R"BZL(    tx.Send(1); tx.Send(2); tx.Send(3);
    Drop(ch);
    if ch.Count = 3 then
      for var k in 0..<3 do n := n * 10 + await ch.Receive(); end;
    end;
)BZL")), "24600\n");
}

// A class item goes back too, and is not disposed: the channel still has it.
// Base: the item is disposed with its task.
BEZEL_TEST(channel_receive_exactly_once_1604, unread_class_item_goes_back) {
    printsWithoutLeak(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public sealed class Item
  public property N: int;
  public constructor(n: int) N := n; end;
  destructor N := 0; end;
end Item;
public class C
  static method Get(ch: Channel<Item>): OwningTask<Item> => ch.Receive();
  static async method Step(i: int): Task<int>
    using var ch := new Channel<Item>();
    using var tx := ch.NewSender();
    tx.Send(new Item(i));
    do
      using var t := Get(ch);
    end;
    if ch.Count = 0 then return 1000; end;
    using var x := await ch.Receive();
    return x.N;
  end Step;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<200 do t := t + await Step(i); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL"), "19900\n");
}

// The issue's worker loop with a synchronous consumer (issue comment of #9377).
// Base: hangs, because the third item never fits into the bounded channel.
BEZEL_TEST(channel_receive_exactly_once_1604, synchronous_consumer_loop_ends) {
    const JitResult r = runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public static class C
  public static async method P(owned tx: ChannelSender<int>): Task
    using var sender := move tx;
    for var i in 1..3 do await sender.SendAsync(i); end;
  end P;
end C;
class D
  public static method Main(): int
    using var ch := new Channel<int>(1);
    var s := ch.NewSender();
    using var p := C.P(move s);
    var sum: int := 0;
    for var i in 1..3 do
      using var r := ch.Receive();
      sum := sum * 10 + r.Result;
    end;
    p.Wait();
    Console.WriteLine(sum);
    return 0;
  end Main;
end D;
)BZL");
    printsWithoutLeak(r, "123\n");
}

// The release of a received string at the task's teardown is safe only if every
// reader takes a reference of its own, also one that awaits a `Task<T>` in a
// generic body at `T = string`. That read took none, for any `Task<string>`.
// The generic body's local still leaks its reference (#9543), so a leak is
// allowed. Base: heap-use-after-free.
BEZEL_TEST(channel_receive_exactly_once_1604, string_awaited_as_a_type_parameter_is_not_freed) {
    const JitResult r = runAotChecked(program("int", R"BZL(  static async method Mk(i: int): Task<string>
    return $"abc{i}";
  end Mk;
  static async method Run<T>(f: (int) -> Task<T>, i: int): Task<T>
    var v := await f(i);
    return v;
  end Run;
)BZL", R"BZL(    var s := await Run<string>(Mk, i);
    n := s.Length;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, 5), "1090\n");
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}
