// fix #11097 (§30.15 / §30.14 / §14.1, v0.369): `Send`, `SendAsync` and
// `TryReceive` in a generic body, over `ChannelSender<T>` / `Channel<T>`.
//
// The item crosses the channel in one word, and how it is put there depends on
// its type: the channel takes a reference to a string, a record or a choice goes
// into a cell. In a generic body the lowering read the written element type,
// `T`, which is neither, so a string was sent without a reference and a record
// failed IR verification. The type is now `T` at the active instantiation
// (§14.1).
//
// Every row is red on the base; its comment gives the base's result. Each
// program calls `Work` 200 times and prints the sum of what it returned.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The sanitizer leg ran, the program printed `out` and exited with 0, and
// neither AddressSanitizer nor LeakSanitizer reported anything.
void printsCleanly(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The same, but a leak is allowed: a received record's own strings are released
// by nobody yet (#9543), in a generic body or not. The harness appends the leak
// report to the output, so `out` is a prefix.
void printsWithoutMemoryError(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, out.size()), out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// A new string and a string held by a local, each sent by the generic method and
// received. Base: heap-use-after-free.
BEZEL_TEST(generic_channel_send_receive_11097,
           send_string_takes_a_reference_spec_30_15_issue_repro) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public class G
  public static method Put<T>(tx: ChannelSender<T>, x: T) where T: sendable
    tx.Send(x);
  end Put;
end G;
public class Program
  static method Work(k: int): int
    using var ch := new Channel<string>();
    using var tx := ch.NewSender();
    var s := "a" + k.ToString();
    G.Put<string>(tx, "a" + k.ToString());
    G.Put<string>(tx, s);
    var t := 0;
    if ch.TryReceive(out var a) then t := t + a!.Length; end if;
    if ch.TryReceive(out var b) then t := t + b!.Length; end if;
    return t + s.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "2070\n");
}

// The first item stays in the channel and goes with it; the second send faults
// on the full channel, and the caller still has its string. Base:
// heap-use-after-free.
BEZEL_TEST(generic_channel_send_receive_11097,
           send_string_not_received_or_refused_spec_30_15) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public class G
  public static method Put<T>(tx: ChannelSender<T>, x: T) where T: sendable
    tx.Send(x);
  end Put;
end G;
public class Program
  static method Work(k: int): int
    using var ch := new Channel<string>(1);
    using var tx := ch.NewSender();
    var s := "a" + k.ToString();
    G.Put<string>(tx, s);
    var t := 0;
    try G.Put<string>(tx, s); catch ChannelFullException => do t := 1; end end try;
    return t + s.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "890\n");
}

// `SendAsync` in a generic method, and `Send` through the sender that a generic
// class holds. Base: heap-use-after-free.
BEZEL_TEST(generic_channel_send_receive_11097,
           send_async_and_sender_field_string_spec_30_15) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public class Out<T> where T: sendable
  private owned readonly _tx: ChannelSender<T>;
  public constructor(owned tx: ChannelSender<T>) _tx := tx; end constructor;
  public method Put(x: T)
    _tx.Send(x);
  end Put;
end Out;
public class G
  public static async method Put<T>(tx: ChannelSender<T>, x: T): Task where T: sendable
    await tx.SendAsync(x);
  end Put;
end G;
public class Program
  static async method Work(k: int): Task<int>
    using var ch := new Channel<string>();
    using var t0 := ch.NewSender();
    using var p := new Out<string>(ch.NewSender());
    await G.Put<string>(t0, "a" + k.ToString());
    p.Put("a" + k.ToString());
    var t := 0;
    if ch.TryReceive(out var a) then t := t + a!.Length; end if;
    if ch.TryReceive(out var b) then t := t + b!.Length; end if;
    return t;
  end Work;
  public static async method Main(): Task<int>
    var tot := 0;
    for var k in 0..<200 do tot := tot + await Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "1380\n");
}

// A record, a choice and a `decimal` sent, received and discarded by generic
// methods. Base: "IR verification failed".
BEZEL_TEST(generic_channel_send_receive_11097,
           value_items_cross_in_a_cell_spec_30_14) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public record Num(A: long, B: int);
public choice Pick
  One(N: int),
  Two(M: long);
end Pick;
public class G
  public static method Put<T>(tx: ChannelSender<T>, x: T) where T: sendable
    tx.Send(x);
  end Put;
  public static method Get<T>(ch: Channel<T>, d: T): T where T: sendable
    if ch.TryReceive(out var o) then return o!; end if;
    return d;
  end Get;
  public static method Drop<T>(ch: Channel<T>): bool where T: sendable
    return ch.TryReceive(out _);
  end Drop;
end G;
public class Program
  static method Work(k: int): int
    var t := 0;
    using var c1 := new Channel<Num>();
    using var s1 := c1.NewSender();
    G.Put<Num>(s1, new Num(5000000000L, k));
    G.Put<Num>(s1, new Num(5000000000L, k));
    var v1 := G.Get<Num>(c1, new Num(0L, 0));
    if G.Drop<Num>(c1) then t := t + 1; end if;
    if v1.A = 5000000000L then t := t + v1.B; end if;
    using var c2 := new Channel<Pick>();
    using var s2 := c2.NewSender();
    G.Put<Pick>(s2, Pick.One(k));
    G.Put<Pick>(s2, Pick.One(k));
    var v2 := G.Get<Pick>(c2, Pick.Two(0L));
    if G.Drop<Pick>(c2) then t := t + 1; end if;
    if v2 = Pick.One(k) then t := t + 1; end if;
    using var c3 := new Channel<decimal>();
    using var s3 := c3.NewSender();
    G.Put<decimal>(s3, 1.5m);
    G.Put<decimal>(s3, 1.5m);
    var v3 := G.Get<decimal>(c3, 0m);
    if G.Drop<decimal>(c3) then t := t + 1; end if;
    if v3 = 1.5m then t := t + 1; end if;
    return t;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "20900\n");
}

// A record that holds a string. Base: "IR verification failed".
BEZEL_TEST(generic_channel_send_receive_11097,
           record_with_string_reads_its_value_spec_30_14) {
    printsWithoutMemoryError(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public record Rec(S: string, N: int);
public class G
  public static method Put<T>(tx: ChannelSender<T>, x: T) where T: sendable
    tx.Send(x);
  end Put;
  public static method Get<T>(ch: Channel<T>, d: T): T where T: sendable
    if ch.TryReceive(out var o) then return o!; end if;
    return d;
  end Get;
  public static method Drop<T>(ch: Channel<T>): bool where T: sendable
    return ch.TryReceive(out _);
  end Drop;
end G;
public class Program
  static method Work(k: int): int
    using var ch := new Channel<Rec>();
    using var tx := ch.NewSender();
    G.Put<Rec>(tx, new Rec("a" + k.ToString(), k));
    var r := G.Get<Rec>(ch, new Rec("", 0));
    return r.S.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "690\n");
}

// `TryReceive(out _)` in a generic method over a class item. Base: the item
// leaked (LeakSanitizer: 3200 bytes in 200 allocations).
BEZEL_TEST(generic_channel_send_receive_11097,
           discarded_class_item_is_disposed_spec_22_6) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public sealed class Msg
  public readonly V: int;
  public constructor(v: int) V := v; end constructor;
end Msg;
public class G
  public static method Put<T>(tx: ChannelSender<T>, owned x: T) where T: sendable
    tx.Send(move x);
  end Put;
  public static method Get<T>(ch: Channel<T>): bool where T: sendable
    return ch.TryReceive(out _);
  end Get;
end G;
public class Program
  static method Work(k: int): int
    using var ch := new Channel<Msg>();
    using var tx := ch.NewSender();
    G.Put<Msg>(tx, new Msg(k));
    if G.Get<Msg>(ch) then return 1; end if;
    return 0;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "200\n");
}
