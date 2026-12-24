// fix #10002 (§30.14, stdlib §1 *Sendability statements*, v0.368): the records
// the standard library declares are value types, so §30.14's value-type rule
// decides them: a value type is sendable unless it is borrow-bearing or one of
// its components is not sendable. The compiler refused every one of them.
//
// Every row is red on the base. The refusals that were already right
// (`CancellationToken`, the span views, a `DictionaryEntry` with a class
// argument) are conformance-corpus cases.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

void didNotCrash(const bezel::test::JitResult& r, int exitCode,
                 const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The six types the ruling names, each as a channel item. `Guid` and
// `Range<T>` are wider than the item word, so 200 rounds also leave one of
// each undelivered.
const char* const kChannelItems = R"bzl(module M;
import System;
import System.Threading;
public class C
  public static async method Main(): Task<int>
    var g := Guid.Parse("01020304-0506-0708-090a-0b0c0d0e0f10");
    for var i in 1..200 do
      using var ids := new Channel<Guid>();
      using var idTx := ids.NewSender();
      idTx.Send(g);
      idTx.Send(g);
      if (await ids.Receive()) <> g then
        return 1;
      end if;
      using var ranges := new Channel<Range<int>>();
      using var rangeTx := ranges.NewSender();
      rangeTx.Send(i..(i + 3));
      rangeTx.Send(0..1);
      var r := await ranges.Receive();
      if r.End! <> i + 3 then
        return 2;
      end if;
    end for;
    using var dates := new Channel<DateTime>();
    using var dateTx := dates.NewSender();
    dateTx.Send(new DateTime(2026, 3, 4));
    Console.WriteLine((await dates.Receive()).Year.ToString());
    using var spans := new Channel<TimeSpan>();
    using var spanTx := spans.NewSender();
    spanTx.Send(TimeSpan.FromSeconds(90));
    Console.WriteLine((await spans.Receive()).TotalSeconds.ToString());
    using var days := new Channel<DateOnly>();
    using var dayTx := days.NewSender();
    dayTx.Send(new DateOnly(2026, 1, 2));
    Console.WriteLine((await days.Receive()).Day.ToString());
    using var times := new Channel<TimeOnly>();
    using var timeTx := times.NewSender();
    timeTx.Send(new TimeOnly(3, 4, 5));
    Console.WriteLine((await times.Receive()).Minute.ToString());
    return 0;
  end Main;
end C;
)bzl";

// A `Range<T>` argument and result, and two results whose type is inferred
// from a lambda. One task is read twice, the others mostly never.
const char* const kSpawn = R"bzl(module M;
import System;
import System.Threading;
public class C
  public static method Widen(r: Range<int>): Range<int> => r.Start!..(r.End! + 1);
  public static method Main(): int
    for var i in 1..200 do
      using var j := Domain.Spawn(C.Widen, i..9);
      j.Wait();
      if j.Result.End! <> 10 then
        return 1;
      end if;
      using var t := Domain.Spawn(lambda() => TimeSpan.FromSeconds(90));
      t.Wait();
      using var g := Domain.Spawn(
          lambda() => Guid.Parse("01020304-0506-0708-090a-0b0c0d0e0f10"));
      g.Wait();
      if i = 200 then
        var span := t.Result;
        Console.WriteLine(span.TotalSeconds.ToString());
        var id := g.Result;
        Console.WriteLine(id.ToString());
      end if;
    end for;
    return 0;
  end Main;
end C;
)bzl";

// The await of a built-in value type copies: `Range<T>` was taken for a class
// (§30.5 Pattern A), because its compiler-made symbol has kind `Class`.
const char* const kAwait = R"bzl(module M;
import System;
import System.Threading;
public class C
  public static async method Bounds(n: int): Task<Range<int>>
    await Task.Delay(1);
    return 3..n;
  end Bounds;
  public static async method Main(): Task<int>
    var r := await Bounds(9);
    Console.WriteLine(r.End!.ToString());
    var s := await Task.FromResult(TimeSpan.FromSeconds(90));
    Console.WriteLine(s.TotalSeconds.ToString());
    return 0;
  end Main;
end C;
)bzl";

// As components: fields of a record, and of a sealed class that owns it.
const char* const kFields = R"bzl(module M;
import System;
import System.Threading;
public record Row(Id: Guid, When: DateTime, Took: TimeSpan?, Lines: Range<int>);
public sealed class Job
  public property Row: Row;
  public property Day: DateOnly;
  public constructor(row: Row, day: DateOnly)
    Row := row;
    Day := day;
  end;
end Job;
public class C
  public static method Run(owned j: Job): int
    return j.Row.Lines.End! + j.Day.Day;
  end Run;
  public static async method Main(): Task<int>
    var row := new Row(Guid.NewGuid(), new DateTime(2026, 3, 4), TimeSpan.FromSeconds(90), 3..9);
    Console.WriteLine((await Domain.Spawn(C.Run, new Job(row, new DateOnly(2026, 1, 2)))).ToString());
    return 0;
  end Main;
end C;
)bzl";

// The other records of the standard library, through `where T: sendable`.
const char* const kConstraint = R"bzl(module M;
import System;
import System.Interop;
import System.Serialization;
public class S<T> where T: sendable
end S;
public class C
  public static method Main(): int
    using var a := new S<JsonOptions>();
    using var b := new S<IntPtr>();
    using var c := new S<UIntPtr>();
    using var d := new S<Ptr<int>>();
    using var e := new S<ReadOnlyStringSpan>();
    using var f := new S<ExceptionInfo>();
    using var g := new S<Range<char>>();
    using var h := new S<DictionaryEntry<int, DateTime>>();
    using var i := new S<FrozenArray<DictionaryEntry<int, int>>>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end C;
)bzl";

// stdlib §4.19 asks for "a sendable value type or string": a borrow-bearing
// record is no element. The base left it undecided and admitted it.
const char* const kFrozenArrayOfToken = R"bzl(module M;
import System;
import System.Threading;
public class C
  public static method Take(a: FrozenArray<CancellationToken>)
  end Take;
  public static method Main(): int => 0;
end C;
)bzl";

}  // namespace

BEZEL_TEST(stdlib_value_sendable_10002, ruled_types_cross_a_channel_spec_30_14) {
    auto r = runAot(kChannelItems);
    didNotCrash(r, 0, "2026\n90\n2\n4\n");
}

BEZEL_TEST(stdlib_value_sendable_10002, spawn_argument_and_results_spec_30_14) {
    auto r = runAot(kSpawn);
    didNotCrash(r, 0, "90\n01020304-0506-0708-090a-0b0c0d0e0f10\n");
}

BEZEL_TEST(stdlib_value_sendable_10002, await_of_a_builtin_value_copies_spec_30_5) {
    auto r = runAot(kAwait);
    didNotCrash(r, 0, "9\n90\n");
}

BEZEL_TEST(stdlib_value_sendable_10002, fields_of_a_record_and_a_sealed_class_spec_30_14) {
    auto r = runAot(kFields);
    didNotCrash(r, 0, "11\n");
}

BEZEL_TEST(stdlib_value_sendable_10002, every_other_stdlib_record_spec_30_14) {
    auto r = runAot(kConstraint);
    didNotCrash(r, 0, "ok\n");
}

BEZEL_TEST(stdlib_value_sendable_10002,
           frozen_array_of_a_borrow_bearing_record_refused_stdlib_4_19) {
    auto r = runAot(kFrozenArrayOfToken);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(
                        r, "FrozenArray<CancellationToken> requires a sendable value type"),
                    1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
