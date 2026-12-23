// fix #11090 (§35.4, §9.7, §30.1, §35.12, v0.369): a choice is borrow-bearing
// when a payload carries a borrow under §9.7. A record of the standard library
// carries one only if its components do, and the compiler took all but five of
// them for a borrow: a choice that holds a `DictionaryEntry<int, int>` was no
// async result and no channel item.
//
// Every row is red on the base. The payloads that do carry a borrow
// (`CancellationToken`, the span views, a `DictionaryEntry` with a class
// argument) are conformance-corpus cases.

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

const char* const kSendable = R"bzl(module M;
import System;
import System.Collections.Generic;
import System.Interop;
import System.Serialization;
public class S<T> where T: sendable
  public static method Ok(): int => 1;
end S;
public choice Opt<T>
  Some(V: T), None;
end Opt;
public choice Entry<T>
  Some(V: DictionaryEntry<int, T>), None;
end Entry;
public choice Options
  Some(V: JsonOptions), None;
end Options;
public choice Address
  Some(V: Ptr<int>, W: IntPtr), None;
end Address;
public choice Info
  Some(V: ExceptionInfo), None;
end Info;
public choice Text
  Some(V: ReadOnlyStringSpan?), None;
end Text;
public class C
  public static method Main(): int
    var n := S<Options>.Ok() + S<Address>.Ok() + S<Info>.Ok() + S<Text>.Ok();
    n := n + S<Opt<JsonOptions>>.Ok() + S<Opt<ExceptionInfo>>.Ok();
    n := n + S<Entry<string>>.Ok() + S<Entry<DateTime>>.Ok();
    n := n + S<Opt<DictionaryEntry<int, DictionaryEntry<int, long>>>>.Ok();
    Console.WriteLine(n);
    return 0;
  end Main;
end C;
)bzl";

const char* const kAsyncAndChannel = R"bzl(module M;
import System;
import System.Collections.Generic;
import System.Threading;
public choice Found
  Entry(V: DictionaryEntry<int, long>), Missing;
end Found;
public class C
  public static async method Find(n: int): Task<Found>
    await Task.Delay(1);
    if n = 0 then return Found.Missing; end if;
    return Found.Entry(new DictionaryEntry<int, long>(n, 5));
  end Find;
  public static method Show(f: Found)
    case f of
      Entry(var e) => Console.WriteLine($"{e.Key}-{e.Value}"),
      Missing => Console.WriteLine("missing")
    end;
  end Show;
  public static async method Main(): Task<int>
    C.Show(await C.Find(0));
    var f := await C.Find(4);
    using var ch := new Channel<Found>();
    using var tx := ch.NewSender();
    tx.Send(f);
    C.Show(await ch.Receive());
    C.Show(f);
    return 0;
  end Main;
end C;
)bzl";

}  // namespace

BEZEL_TEST(choice_of_stdlib_record_11090, payloads_that_hold_copies_are_sendable_spec_35_12) {
    prints(runAot(kSendable), "9\n");
}

BEZEL_TEST(choice_of_stdlib_record_11090, async_result_and_channel_item_spec_30_1) {
    prints(runAot(kAsyncAndChannel), "missing\n4-5\n4-5\n");
}
