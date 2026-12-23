// fix #11089 (stdlib §9.8, §6.9, spec §30.5, v0.369): `Range<T>` is a record.
// stdlib §6.9: for a sendable value-typed item "the ownership modifiers drop
// out". The kind of its compiler-made symbol reads `Class`, and
// the places that ask "class or interface?" of a channel item, an async result
// and an owning buffer's element read that kind: a `Range<T>` held in a
// variable was refused as a borrow.
//
// Every row is red on the base.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

void prints(const bezel::test::JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const char* const kChannel = R"bzl(module M;
import System;
import System.Threading;
public class C
  public static method Forward(tx: ChannelSender<Range<int>>, r: Range<int>)
    tx.Send(r);
  end Forward;
  public static async method Main(): Task<int>
    using var ch := new Channel<Range<int>>();
    using var tx := ch.NewSender();
    using var maybe := new Channel<Range<int>?>();
    using var maybeTx := maybe.NewSender();
    var total := 0;
    for var i in 1..50 do
      var r := i..100;
      tx.Send(r);
      await tx.SendAsync(r);
      C.Forward(tx, r);
      maybeTx.Send(r);
      var a := await ch.Receive();
      var b := await ch.Receive();
      if ch.TryReceive(out var c) and c <> null then
        total := total + a.Start! + b.Start! + c.Start! + r.End!;
      end if;
      var m := await maybe.Receive();
      if m <> null then total := total + m.Start!; end if;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)bzl";

const char* const kAsyncResult = R"bzl(module M;
import System;
import System.Threading;
public class C
  public static async method FromParameter(r: Range<int>): Task<Range<int>>
    await Task.Delay(1);
    return r;
  end FromParameter;
  public static async method FromLocal(n: long): Task<Range<long>>
    await Task.Delay(1);
    var r := n..9L;
    return r;
  end FromLocal;
  public static async method Maybe(r: Range<int>?): Task<Range<int>?>
    await Task.Delay(1);
    return r;
  end Maybe;
  public static async method Main(): Task<int>
    var a := await C.FromParameter(1..5);
    var b := await C.FromLocal(2L);
    var c := await C.Maybe(3..7);
    var d := await C.Maybe(null);
    Console.WriteLine($"{a.Start}-{a.End} {b.Start}-{b.End}");
    if c <> null and d = null then Console.WriteLine($"{c.Start}-{c.End}"); end if;
    return 0;
  end Main;
end C;
)bzl";

const char* const kOwningBuffer = R"bzl(module M;
import System;
import System.Collections.Generic;
public class C
  public static method Main(): int
    using var b := new OwningBuffer<Range<int>>(2);
    var r := 1..5;
    b[0] := r;
    b[1] := b[0];
    Console.WriteLine($"{b[1].Start}-{b[1].End} {r.End}");
    return 0;
  end Main;
end C;
)bzl";

}  // namespace

BEZEL_TEST(range_value_transfer_11089, a_channel_item_is_copied_stdlib_6_9) {
    // Per round 3 * i + 100, and i again from the nullable channel.
    prints(runAot(kChannel), "10100\n");
}

BEZEL_TEST(range_value_transfer_11089, an_async_result_is_copied_spec_30_5) {
    prints(runAot(kAsyncResult), "1-5 2-9\n3-7\n");
}

BEZEL_TEST(range_value_transfer_11089, a_buffer_element_is_copied_spec_28_11) {
    prints(runAot(kOwningBuffer), "1-5 5\n");
}
