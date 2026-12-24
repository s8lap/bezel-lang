// fix #10985 (§30.14 class rule 1, v0.376): a `closed` generic class was
// refused as not sendable whenever a subclass held a field of the type
// parameter.
//
// §30.14, verbatim: a class is transfer-closed when "it is `closed` and every
// class in its module-closed hierarchy is itself transfer-closed (then the
// whole closed hierarchy is sendable)". The subclasses were weighed as they are
// declared, without type arguments, so a field `V: T?` of `S<T>: B<T>` was
// judged as a bare `T` at `B<int>` too. The subclass now takes the arguments of
// the closed class through its base clause.
//
// The first three rows are red on the base: it refuses the programs. The last
// two are controls that are green on the base; each is red under a wrong fix:
//   - leaving out a subclass whose base clause does not unify with the
//     instantiation leaves out `S<T>: B<T>` at `B<int?>`, and its borrow
//     crosses a domain;
//   - passing the arguments on in a hierarchy that grows them has no end.
// The verdicts of the other shapes are corpus candidates.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// `hierarchy`, and a Main that needs `type` to be sendable and prints 7.
std::string needsSendable(const std::string& hierarchy, const std::string& type) {
    return R"bzl(module M;
public class Klass
  public property N: int := 0;
end Klass;
public class Box<T>
  public property N: int := 0;
end Box;
)bzl" + hierarchy + R"bzl(
public class C0
  public static method Need<X>(): int where X: sendable => 7;
  public static method Main(): int
    Console.WriteLine(Need<)bzl" + type + R"bzl(>());
    return 0;
  end Main;
end C0;
)bzl";
}

}  // namespace

BEZEL_TEST(closed_generic_class_sendable_10985,
           subclass_field_of_the_parameter_at_int_admitted_spec_30_14_rule_1) {
    auto r = runAot(needsSendable(R"bzl(
public closed class B<T>
  public property N: int := 0;
end B;
public sealed class S<T>: B<T>
  public property V: T? := null;
end S;
)bzl", "B<int>"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// The arguments follow the base clause, not the position, through a middle
// `closed` class: `F` is an `int?` here and would be a `Klass?` by position.
BEZEL_TEST(closed_generic_class_sendable_10985,
           swapped_parameters_through_a_middle_class_admitted_spec_30_14_rule_1) {
    auto r = runAot(needsSendable(R"bzl(
public closed class B<T, U>
  public property N: int := 0;
end B;
public closed class Mid<T, U>: B<U, T>
  public property K: int := 0;
end Mid;
public sealed class S<A, C>: Mid<A, C>
  public property F: C? := null;
end S;
)bzl", "B<int, Klass>"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// An instance of the subclass crosses a channel, 200 times.
BEZEL_TEST(closed_generic_class_sendable_10985,
           instances_cross_a_channel_spec_30_15) {
    auto r = runAot(R"bzl(module M;
import System.Threading;
public closed class B<T>
  public property N: int := 0;
end B;
public sealed class S<T>: B<T>
  public V: T? := null;
end S;
public class C0
  static method Make(k: int): owned B<string>
    var s := new S<string>();
    s.V := $"text number {k}";
    return s;
  end Make;
  static async method One(k: int): Task<int>
    using var ch := new Channel<B<string>>();
    using var tx := ch.NewSender();
    tx.Send(Make(k));
    using var rt := ch.Receive();
    using var got := await rt;
    var s := got as S<string>;
    if s = null then return 0; end if;
    return (s!.V ?? "").Length;
  end One;
  public static async method Main(): Task
    var sum := 0;
    for var i in 100..<300 do sum := sum + await One(i); end for;
    Console.WriteLine(sum);
  end Main;
end C0;
)bzl");
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3000\n"));
}

BEZEL_TEST(closed_generic_class_sendable_10985,
           borrow_in_a_subclass_at_a_nullable_argument_refused_spec_30_14_rule_3) {
    auto r = runAot(needsSendable(R"bzl(
public closed class B<T>
  public property N: int := 0;
end B;
public sealed class S<T>: B<T>
  public F: Klass? := null;
end S;
)bzl", "B<int?>"));
    BEZEL_EXPECT_EQ(
        diagnosticMessageCount(r, "does not satisfy the constraint `where X: sendable`"),
        1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// `B<int>` leads to `B<Box<int>>`, `B<Box<Box<int>>>` and so on: no walk reads
// them all, and none has to, for no field depends on the argument.
BEZEL_TEST(closed_generic_class_sendable_10985,
           hierarchy_that_grows_its_arguments_ends_admitted_spec_30_14_rule_1) {
    auto r = runAot(needsSendable(R"bzl(
public closed class B<T>
  public property N: int := 0;
end B;
public sealed class S<T>: B<T>
  public owned Next: B<Box<T>>? := null;
end S;
)bzl", "B<int>"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}
