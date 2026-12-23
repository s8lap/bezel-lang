// fix #10923 (§30.3, §30.15, v0.368): the result of a `Channel<T>.Receive()`
// task is the item, as the result of any `Task<T>` is a T. An aggregate item (a
// record, a choice, an inline array, a `decimal`, a nullable value) was stored
// as the address of its heap cell, and only an `await` written directly on
// `ch.Receive()` followed that address. Every other reader of the task took the
// address for the item.
//
// The rows cover the ways a task gets to its reader. Each calls `Step` 200
// times and prints a sum. A received item's strings leak until #9543, so the
// rows with a string allow a leak; the others assert that nothing leaks.

#include <string>

#include "support/Diagnostic.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

// The sanitizer leg ran, the program printed `out`, and there is no memory
// error. A leak is allowed: LeakSanitizer's report follows `out`.
void prints(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, out.size()), out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void printsWithoutLeak(const JitResult& r, const std::string& out) {
    prints(r, out);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

std::string program(const std::string& elem, const std::string& helpers,
                    const std::string& body) {
    return R"BZL(module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record P2(A: int, B: int);
public record SBox(Value: string);
public choice Q Some(V: string), None; end Q;
public class C
)BZL" + helpers + R"BZL(  static async method Step(i: int): Task<int>
    using var ch := new Channel<)BZL" + elem + R"BZL(>();
    using var tx := ch.NewSender();
)BZL" + body + R"BZL(  end Step;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<200 do t := t + await Step(i); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL";
}

}  // namespace

// The issue's shape, awaited twice (a `Task<T>` is awaited any number of times,
// §30.4). Base: another value.
BEZEL_TEST(channel_receive_task_result_10923, local_awaited_twice) {
    printsWithoutLeak(runAotChecked(program("P2", "", R"BZL(    tx.Send(new P2(i, 1));
    using var t := ch.Receive();
    var a := await t;
    var b := await t;
    return a.A + b.A + b.B;
)BZL")), "40000\n");
}

// The item arrives after the `Receive`. Base: heap-buffer-overflow.
BEZEL_TEST(channel_receive_task_result_10923, item_sent_to_a_waiting_receive) {
    printsWithoutLeak(runAotChecked(program("[3]int", "", R"BZL(    using var t := ch.Receive();
    tx.Send([1, 2, i]);
    var a := await t;
    return a[0] + a[2];
)BZL")), "20100\n");
}

// A record with a string. Base: heap-buffer-overflow.
BEZEL_TEST(channel_receive_task_result_10923, record_with_a_string) {
    prints(runAotChecked(program("SBox", "", R"BZL(    tx.Send(new SBox($"abc{i}"));
    using var t := ch.Receive();
    var b := await t;
    return b.Value.Length;
)BZL")), "1090\n");
}

// A choice from a helper that returns the task. Base: heap-buffer-overflow.
BEZEL_TEST(channel_receive_task_result_10923, choice_from_a_returned_task) {
    prints(runAotChecked(program("Q", R"BZL(  static method Get(ch: Channel<Q>): Task<Q> => ch.Receive();
)BZL", R"BZL(    tx.Send(Q.Some($"abc{i}"));
    var b := await Get(ch);
    var n := 0;
    case b of
      Q.Some(v) => n := v.Length,
      Q.None => n := 0
    end;
    return n;
)BZL")), "1090\n");
}

// A nullable value through a parameter. Base: another value.
BEZEL_TEST(channel_receive_task_result_10923, nullable_through_a_parameter) {
    printsWithoutLeak(runAotChecked(program("int?", R"BZL(  static async method Read(t: Task<int?>): Task<int>
    var v := await t;
    if v <> null then return v!; end;
    return 1000;
  end Read;
)BZL", R"BZL(    tx.Send(i);
    using var t := ch.Receive();
    return await Read(t);
)BZL")), "19900\n");
}

// `Task.WhenAll<T>` copies a T out of each input. Base: another value.
BEZEL_TEST(channel_receive_task_result_10923, when_all_collects_the_items) {
    prints(runAotChecked(program("P2", "", R"BZL(    tx.Send(new P2(i, 1));
    tx.Send(new P2(1, 1));
    using var t := ch.Receive();
    using var u := ch.Receive();
    using var ts := new Array<Task<P2>>();
    ts.Add(t);
    ts.Add(u);
    using var all := Task.WhenAll(ts);
    var rs := await all;
    return rs[0].A + rs[1].A;
)BZL")), "20100\n");
}

// A generic body knows the item only as `T`, also when it awaits
// `ch.Receive()` directly. Base: another value.
BEZEL_TEST(channel_receive_task_result_10923, generic_body_receives) {
    printsWithoutLeak(runAotChecked(program("P2", R"BZL(  static async method Next<T>(ch: Channel<T>): Task<T> where T: sendable
    var v := await ch.Receive();
    return v;
  end Next;
)BZL", R"BZL(    tx.Send(new P2(i, 1));
    var b := await Next<P2>(ch);
    return b.A;
)BZL")), "19900\n");
}

// `.Result`. Base: heap-buffer-overflow.
BEZEL_TEST(channel_receive_task_result_10923, result_read) {
    printsWithoutLeak(runAotChecked(program("decimal", R"BZL(  static method Read(t: Task<decimal>): decimal => t.Result;
)BZL", R"BZL(    tx.Send(1.5m);
    using var t := ch.Receive();
    if Read(t) = 1.5m then return 1; end;
    return 0;
)BZL")), "200\n");
}

// The standard library's records that are wider than a word (sendable since
// #10002). Base: heap-buffer-overflow for each.
BEZEL_TEST(channel_receive_task_result_10923, standard_library_records) {
    prints(runAotChecked(R"BZL(module M;
import System;
import System.Collections;
import System.Serialization;
import System.Threading;
public class C
  static async method Bound<T>(ch: Channel<T>): Task<T> where T: sendable
    using var t := ch.Receive();
    var v := await t;
    return v;
  end Bound;
  static async method Step(i: int): Task<int>
    var n := 0;
    using var c1 := new Channel<Guid>();
    using var t1 := c1.NewSender();
    var g := Guid.Parse("01020304-0506-0708-090a-0b0c0d0e0f10");
    t1.Send(g);
    if (await Bound<Guid>(c1)) = g then n := n + 1; end;
    using var c2 := new Channel<Range<int>>();
    using var t2 := c2.NewSender();
    t2.Send(i..(i + 7));
    using var r2 := c2.Receive();
    var v2 := await r2;
    if v2.End! = i + 7 then n := n + 10; end;
    using var c3 := new Channel<JsonOptions>();
    using var t3 := c3.NewSender();
    t3.Send(new JsonOptions(true, 3, false, true, i));
    using var r3 := c3.Receive();
    var v3 := await r3;
    if v3.MaxDepth = i then n := n + 100; end;
    using var c4 := new Channel<DictionaryEntry<string, long>>();
    using var t4 := c4.NewSender();
    t4.Send(new DictionaryEntry<string, long>($"abc{i}", 41L));
    using var r4 := c4.Receive();
    var v4 := await r4;
    if v4.Value = 41L and v4.Key = $"abc{i}" then n := n + 1000; end;
    using var c5 := new Channel<ExceptionInfo>();
    using var t5 := c5.NewSender();
    t5.Send(new ExceptionInfo($"abc{i}", "q", "z"));
    using var r5 := c5.Receive();
    var v5 := await r5;
    if v5.TypeName = $"abc{i}" then n := n + 10000; end;
    using var c6 := new Channel<ReadOnlyStringSpan>();
    using var t6 := c6.NewSender();
    t6.Send(new ReadOnlyStringSpan($"hello{i}", 1, 3));
    using var r6 := c6.Receive();
    var v6 := await r6;
    if v6.Length = 3 and v6.Source = $"hello{i}" then n := n + 100000; end;
    return n;
  end Step;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<200 do t := t + await Step(i); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL"), "22222200\n");
}

// Nobody reads the item, and its task is not a local that `ch.Receive()`
// initializes: the item goes back to the channel in its cell, and is disposed
// with the channel, strings included. Base: the cell and the string leak.
BEZEL_TEST(channel_receive_task_result_10923, unread_item_of_a_disposed_task_is_released) {
    printsWithoutLeak(runAotChecked(program("SBox", R"BZL(  static method Get(ch: Channel<SBox>): Task<SBox> => ch.Receive();
  static method Carry(tx: ChannelSender<SBox>, s: string) tx.Send(new SBox(s)); end Carry;
)BZL", R"BZL(    var s := $"abc{i}";
    Carry(tx, s);
    do
      using var t := Get(ch);
    end;
    return s.Length;
)BZL")), "1090\n");
}
