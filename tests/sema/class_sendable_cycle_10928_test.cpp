// fix #10928 (§30.14, v0.368): "The check over recursive and mutually-recursive
// class types is coinductive: assume the types under test sendable, then check
// the rules". The compiler remembered the DECLARATION under test, so a
// `P<Klass>` met inside `P<int>` was assumed sendable and never checked: a
// borrow crossed the domain boundary in it (use-after-free).
//
// Every row is red on the base, which admits the program. The recursive types
// that stay sendable are conformance-corpus cases.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's own program: `Klass` is freed before the receiver reads it.
const char* const kIssue = R"bzl(module M;
import System.Threading;
public class Klass
  public property M: int := 41;
end Klass;
public sealed class P<T>
  public property V: T? := null;
  public owned Next: P<Klass>? := null;
end P;
public class C
  public static method Outer(tx: ChannelSender<P<int>>)
    using var k := new Klass();
    Fill(tx, k);
  end Outer;
  public static method Fill(tx: ChannelSender<P<int>>, k: Klass)
    var p := new P<int>();
    var q := new P<Klass>();
    q.V := k;
    p.Next := q;
    tx.Send(move p);
  end Fill;
  public static async method Main(): Task<int>
    using var ch := new Channel<P<int>>();
    using var tx := ch.NewSender();
    C.Outer(tx);
    using var b := await ch.Receive();
    Console.WriteLine(b.Next!.V!.M);
    return 0;
  end Main;
end C;
)bzl";

// Two steps away: `P<int>` owns a `Q<int>`, which owns a `P<Klass>`.
const char* const kThroughSecondClass = R"bzl(module M;
import System.Threading;
public class Klass
  public property M: int := 41;
end Klass;
public sealed class P<T>
  public property V: T? := null;
  public owned Q: Q<T>? := null;
end P;
public sealed class Q<T>
  public owned Back: P<Klass>? := null;
end Q;
public class S<T> where T: sendable
end S;
public class C
  public static method Main(): int
    using var s := new S<P<int>>();
    return 0;
  end Main;
end C;
)bzl";

// The arguments change places: `P<int, Klass>` owns a `P<Klass, int>`.
const char* const kSwapped = R"bzl(module M;
import System.Threading;
public class Klass
  public property M: int := 41;
end Klass;
public sealed class P<A, B>
  public property V: A? := null;
  public owned Next: P<B, A>? := null;
end P;
public class S<T> where T: sendable
end S;
public class C
  public static method Main(): int
    using var s := new S<P<int, Klass>>();
    return 0;
  end Main;
end C;
)bzl";

// The same with two built-in classes, which only their names tell apart.
// `Mutex` is sendable and `CancellationTokenSource` is not (stdlib §6.1).
const char* const kSwappedBuiltins = R"bzl(module M;
import System.Threading;
public class Klass
  public property M: int := 41;
end Klass;
public sealed class P<A, B>
  public owned V: A? := null;
  public owned Next: P<B, A>? := null;
end P;
public class S<T> where T: sendable
end S;
public class C
  public static method Main(): int
    using var s := new S<P<Mutex, CancellationTokenSource>>();
    return 0;
  end Main;
end C;
)bzl";

}  // namespace

BEZEL_TEST(class_sendable_cycle_10928, owned_field_at_another_argument_refused_spec_30_14) {
    auto r = runAot(kIssue);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "type argument `P` of `Channel<T>` is not sendable"), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

BEZEL_TEST(class_sendable_cycle_10928, through_a_second_class_refused_spec_30_14) {
    auto r = runAot(kThroughSecondClass);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "does not satisfy the constraint `where T: sendable`"), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

BEZEL_TEST(class_sendable_cycle_10928, swapped_arguments_refused_spec_30_14) {
    auto r = runAot(kSwapped);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "does not satisfy the constraint `where T: sendable`"), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

BEZEL_TEST(class_sendable_cycle_10928, swapped_builtin_arguments_refused_spec_30_14) {
    auto r = runAot(kSwappedBuiltins);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "does not satisfy the constraint `where T: sendable`"), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
