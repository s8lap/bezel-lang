// narrow #10880 (§30.15 / §30.14 / §28.9, v0.368): a record, choice or inline
// array received from a channel had its strings freed before the receiver read
// them. The aggregate item crosses in a heap cell; the decoder released the
// cell's string references and then handed the value over (#5413).
//
// The rule: the cell holds one reference to each string of the copy in it, and
// the send takes that reference itself whatever the sent expression is ("a
// sendable record crosses as a copy", §30.14; *Held while referenced*, §28.9).
// An item nobody receives gives them up with its cell; for a received one they
// move to the receiver.
//
// No receiver releases them yet (#9543), so the rows that receive a value assert
// what it reads and that no memory error is reported, and allow a leak. The rows
// in which a construction that carries the caller's string is not received
// assert that nothing leaks: the cell gave up exactly what it took. (The sent
// expression's own references are not this fix's: a fresh construction's and a
// sent local's still leak when nothing receives the item, as on the base, until
// #9543.)
//
// Every row but the two marked BOUNDARY CONTROL is red on the base; the comment
// on each row gives the base's result. A row's program calls `Step` 200 times
// and prints the sum of the lengths read: 1090 for "abc0" to "abc199".

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The sanitizer leg really ran, the program printed `out`, and neither
// AddressSanitizer nor the over-release check fired. A leak is allowed: the
// harness appends LeakSanitizer's report to the output, so `out` is a prefix.
void readsTheRightValue(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, out.size()), out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The same, the program exited with 0, and LeakSanitizer reported nothing.
void readsTheRightValueWithoutLeak(const JitResult& r, const std::string& out) {
    readsTheRightValue(r, out);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

// `Step` with `body` over a fresh `Channel<elem>`, called 200 times;
// `helpers` are further members of the class.
std::string program(const std::string& elem, const std::string& helpers,
                    const std::string& body) {
    return R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public record SBox(Value: string);
public record Outer(I: SBox, N: int);
public record NS(S: string?, N: int);
public record OR(B: SBox?, N: int);
public choice Q Some(V: string), None; end Q;
public class C
  static method Use(b: SBox): int => b.Value.Length;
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

// The issue's program. Base: SEGV.
BEZEL_TEST(channel_received_aggregate_string_10880, issue_repro_prints_the_received_string) {
    const JitResult r = runAotChecked(R"BZL(module M;
import System.Threading;
public record SBox(Value: string);
public class C
  public static async method Main(): Task<int>
    using var ch := new Channel<SBox>();
    using var tx := ch.NewSender();
    var i := 5;
    tx.Send(new SBox($"abc{i}"));
    var b := await ch.Receive();
    Console.WriteLine(b.Value);
    return 0;
  end Main;
end C;
)BZL");
    readsTheRightValue(r, "abc5\n");
}

// A nested record. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_nested_record) {
    const JitResult r = runAotChecked(program("Outer", "", R"BZL(    tx.Send(new Outer(new SBox($"abc{i}"), i));
    var b := await ch.Receive();
    return b.I.Value.Length;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// A choice. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_choice) {
    const JitResult r = runAotChecked(program("Q", "", R"BZL(    tx.Send(Q.Some($"abc{i}"));
    var b := await ch.Receive();
    var n := 0;
    case b of
      Q.Some(v) => n := v.Length,
      Q.None => n := 0
    end;
    return n;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// An inline array. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_inline_array) {
    const JitResult r = runAotChecked(program("[2]string", "", R"BZL(    tx.Send([$"abc{i}", "k"]);
    var b := await ch.Receive();
    return b[0].Length;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// A dictionary's entry, sent as `Channel<DictionaryEntry<string, int>>` and
// received after the dictionary has died. The entry is a record without a
// declaration (stdlib §4.8), and the cell now takes its key's reference by the
// walk a box uses (#10047). Base (828a0a352): heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_dictionary_entry) {
    const JitResult r = runAotChecked(R"BZL(module M;
import System;
import System.Collections;
import System.Threading;
import System.Threading.Tasks;
public class C
  static method Send1(tx: ChannelSender<DictionaryEntry<string, int>>, i: int)
    var d := new Dictionary<string, int>();
    d.Add($"abc{i}", i);
    for var kv in d do tx.Send(kv); end for;
  end Send1;
  static async method Step(i: int): Task<int>
    using var ch := new Channel<DictionaryEntry<string, int>>();
    using var tx := ch.NewSender();
    Send1(tx, i);
    var g := await ch.Receive();
    return g.Key.Length;
  end Step;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<200 do t := t + await Step(i); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL");
    readsTheRightValue(r, "1090\n");
}

// The received value is an argument and has no local. Base:
// heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_temporary_argument) {
    const JitResult r = runAotChecked(program("SBox", "", R"BZL(    tx.Send(new SBox($"abc{i}"));
    return Use(await ch.Receive());
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// A copy of a component outlives the local that received it. Base:
// heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, copied_component_outlives_the_received_local) {
    const JitResult r = runAotChecked(program("Outer", "", R"BZL(    var keep := new SBox("");
    if i >= 0 then
      tx.Send(new Outer(new SBox($"abc{i}"), i));
      var b := await ch.Receive();
      keep := b.I;
    end;
    return keep.Value.Length;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// `TryReceive(out var b)`. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, try_receive_out_var) {
    const JitResult r = runAotChecked(program("SBox", "", R"BZL(    tx.Send(new SBox($"abc{i}"));
    if ch.TryReceive(out var b) then return b!.Value.Length; end;
    return 0;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// The `ReceiveAll` drain, two items per call. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, receive_all_drain) {
    const JitResult r = runAotChecked(program("SBox", "", R"BZL(    tx.Send(new SBox($"abc{i}"));
    tx.Send(new SBox($"abc{i}"));
    ch.Close();
    var n := 0;
    await for var b in ch.ReceiveAll() do n := n + b.Value.Length; end;
    return n;
)BZL"));
    readsTheRightValue(r, "2180\n");
}

// `SendAsync`. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, send_async_then_receive) {
    const JitResult r = runAotChecked(program("SBox", "", R"BZL(    await tx.SendAsync(new SBox($"abc{i}"));
    var b := await ch.Receive();
    return b.Value.Length;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// §5.1 "Nullable conversions" (fix #10924): an `SBox` sent to a
// `Channel<SBox?>`. Base: heap-buffer-overflow (the cell held an `SBox`, the
// receiver read an `SBox?`).
BEZEL_TEST(channel_received_aggregate_string_10880, nullable_element_is_converted_before_it_is_sent) {
    const JitResult r = runAotChecked(program("SBox?", "", R"BZL(    tx.Send(new SBox($"abc{i}"));
    var b := await ch.Receive();
    if b <> null then return b!.Value.Length; end;
    return 0;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// The sent construction carries the caller's string, which the caller reads
// after the item was received. Base: refcount over-release.
BEZEL_TEST(channel_received_aggregate_string_10880, received_construction_carrying_a_borrowed_string) {
    const JitResult r = runAotChecked(program("SBox", R"BZL(  static method Carry(tx: ChannelSender<SBox>, s: string) tx.Send(new SBox(s)); end Carry;
)BZL", R"BZL(    var s := $"abc{i}";
    Carry(tx, s);
    var b := await ch.Receive();
    return b.Value.Length + s.Length;
)BZL"));
    readsTheRightValue(r, "2180\n");
}

// The string sits in a nullable record component, and the sender's own
// local is gone when the item is received. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_nullable_record_component) {
    const JitResult r = runAotChecked(program("OR", R"BZL(  static method Carry(tx: ChannelSender<OR>, s: string) tx.Send(new OR(new SBox(s), 1)); end Carry;
  static method Send2(tx: ChannelSender<OR>, i: int)
    var s := $"abc{i}";
    Carry(tx, s);
  end Send2;
)BZL", R"BZL(    Send2(tx, i);
    var b := await ch.Receive();
    return b.B!.Value.Length;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// An inline array of `string?`, the same way. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, received_nullable_string_slots) {
    const JitResult r = runAotChecked(program("[2]string?", R"BZL(  static method Carry(tx: ChannelSender<[2]string?>, s: string) tx.Send([s, null]); end Carry;
  static method Send2(tx: ChannelSender<[2]string?>, i: int)
    var s := $"abc{i}";
    Carry(tx, s);
  end Send2;
)BZL", R"BZL(    Send2(tx, i);
    var b := await ch.Receive();
    return b[0]!.Length;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// A local sent twice and read afterwards; both items are discarded. The
// sender keeps its own reference, which leaks (#9543). Base: refcount
// over-release.
BEZEL_TEST(channel_received_aggregate_string_10880, sender_keeps_its_own_reference) {
    const JitResult r = runAotChecked(program("SBox", R"BZL(  static method SendLocal(tx: ChannelSender<SBox>, i: int, times: int): int
    var r := new SBox($"abc{i}");
    for var k in 0..<times do tx.Send(r); end;
    return r.Value.Length;
  end SendLocal;
)BZL", R"BZL(    var n := SendLocal(tx, i, 2);
    while ch.TryReceive(out _) do n := n + 0; end;
    return n;
)BZL"));
    readsTheRightValue(r, "1090\n");
}

// A construction that carries the caller's string is received by
// `TryReceive(out _)`. Base: heap-use-after-free.
BEZEL_TEST(channel_received_aggregate_string_10880, discarded_construction_carrying_a_borrowed_string) {
    const JitResult r = runAotChecked(program("NS", R"BZL(  static method Carry(tx: ChannelSender<NS>, s: string) tx.Send(new NS(s, 1)); end Carry;
)BZL", R"BZL(    var s := $"abc{i}";
    Carry(tx, s);
    var ok := ch.TryReceive(out _);
    return s.Length;
)BZL"));
    readsTheRightValueWithoutLeak(r, "1090\n");
}

// BOUNDARY CONTROL (green on the base): a construction that carries the
// caller's string is never delivered. Red under a rule that releases what the
// cell did not take (a8915ea5e: refcount over-release).
BEZEL_TEST(channel_received_aggregate_string_10880, control_undelivered_construction_carrying_a_borrowed_string) {
    const JitResult r = runAotChecked(program("NS", R"BZL(  static method Carry(tx: ChannelSender<NS>, s: string) tx.Send(new NS(s, 1)); end Carry;
)BZL", R"BZL(    var s := $"abc{i}";
    Carry(tx, s);
    return s.Length;
)BZL"));
    readsTheRightValueWithoutLeak(r, "1090\n");
}

// BOUNDARY CONTROL (green on the base): the same, refused by a closed
// channel. Red under the same rule (a8915ea5e: heap-use-after-free).
BEZEL_TEST(channel_received_aggregate_string_10880, control_refused_construction_carrying_a_borrowed_string) {
    const JitResult r = runAotChecked(program("SBox", R"BZL(  static method G2(s: string): SBox => new SBox(s);
  static method Carry(tx: ChannelSender<SBox>, s: string)
    try tx.Send(G2(s)); catch ChannelClosedException => Console.Write(""); end try;
  end Carry;
)BZL", R"BZL(    ch.Close();
    var s := $"abc{i}";
    Carry(tx, s);
    return s.Length;
)BZL"));
    readsTheRightValueWithoutLeak(r, "1090\n");
}
