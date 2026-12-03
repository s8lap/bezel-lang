// Sema - §7.5 / §26.5 rule 2 / #10222: the `?.` spelling of a call to a member
// of a GENERIC extension block substitutes the receiver's binding of the
// block's type parameter into the call's RETURN type, as the `.` spelling does.
//
// §7.5 (v0.361): `a?.m(args)` is `a.m(args)` when `a` is non-null, lifted to
// nullable. §26.5 rule 2 binds `E` of `extension Array<E>` from the receiver.
// DEFECT (MEASURED on #10200's tip): `xs?.First2()` with `First2(): E` left the
// result typed at the free `E`; the use failed to lower (#3079 warning) and
// nothing printed.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

const char* kIssueRepro = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method First2(): E return this[0]; end First2;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  var r := xs?.First2();
  Console.WriteLine((r ?? "none").ToUpper());
  return 0; end Main; end Program;
)bzl";

const char* kIntElement = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method First2(): E return this[0]; end First2;
end extension;
public class Program public static method Main(): int
  var xs: Array<int> := [7, 8];
  var r := xs?.First2();
  Console.WriteLine((r ?? -1).ToString());
  return 0; end Main; end Program;
)bzl";

const char* kStringElement = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method First2(): E return this[0]; end First2;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["xy", "z"];
  var r := xs?.First2();
  Console.WriteLine(r ?? "none");
  return 0; end Main; end Program;
)bzl";

const char* kIfaceHead = R"bzl(module M;
import System;
import System.Collections.Generic;
extension IEnumerable<T>
  public method CountIf(f: (T) -> bool): int
    var n := 0;
    for var x in this do if f(x) then n := n + 1; end; end;
    return n; end CountIf;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["a", "bb", "ccc"];
  var r := xs?.CountIf(lambda(s) => s.Length > 1);
  Console.WriteLine((r ?? -1).ToString());
  return 0; end Main; end Program;
)bzl";

const char* kIfaceTyped = R"bzl(module M;
import System;
import System.Collections.Generic;
extension IEnumerable<T>
  public method CountIf(f: (T) -> bool): int
    var n := 0;
    for var x in this do if f(x) then n := n + 1; end; end;
    return n; end CountIf;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["a", "bb", "ccc"];
  var r := xs?.CountIf(lambda(s: string): bool => s.Length > 1);
  Console.WriteLine((r ?? -1).ToString());
  return 0; end Main; end Program;
)bzl";

const char* kForOverThis = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method CountIf(f: (E) -> bool): int
    var n := 0;
    for var x in this do if f(x) then n := n + 1; end; end;
    return n; end CountIf;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["a", "bb", "ccc"];
  var r := xs?.CountIf(lambda(s) => s.Length > 1);
  Console.WriteLine((r ?? -1).ToString());
  return 0; end Main; end Program;
)bzl";

const char* kIndexLoop = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method SumLen(f: (E) -> int): int
    var n := 0;
    var i := 0;
    while i < this.Count do n := n + f(this[i]); i := i + 1; end;
    return n; end SumLen;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["a", "bb", "ccc"];
  var r := xs?.SumLen(lambda(s) => s.Length);
  Console.WriteLine((r ?? -1).ToString());
  return 0; end Main; end Program;
)bzl";

const char* kDoubleElement = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Apply(f: (E) -> double): double return f(this[0]); end Apply;
end extension;
public class Program public static method Main(): int
  var xs: Array<double> := [2.5];
  var r := xs?.Apply(lambda(e) => e * 2.0);
  Console.WriteLine((r ?? -1.0).ToString());
  return 0; end Main; end Program;
)bzl";

// 200 iterations: a heap-managed `string` element returned through `?.`; a
// per-iteration leak would show as 200 leaked allocations under LeakSanitizer.
const char* kLeakLoop = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method First2(): E return this[0]; end First2;
end extension;
public class Program public static method Main(): int
  var n := 0;
  var i := 0;
  while i < 200 do
    var xs: Array<string> := ["ab" + i.ToString()];
    var r := xs?.First2();
    n := n + (r ?? "").Length;
    i := i + 1;
  end while;
  Console.WriteLine(n.ToString());
  return 0; end Main; end Program;
)bzl";

}  // namespace

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, issue_repro_prints_AB) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "AB\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, int_element_lifts_to_nullable) {
    auto r = runAot(kIntElement);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, string_element_prints_value) {
    auto r = runAot(kStringElement);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "xy\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, iface_head_extension_lambda_prints_two) {
    auto r = runAot(kIfaceHead);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, iface_head_typed_lambda_prints_two) {
    auto r = runAot(kIfaceTyped);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, for_over_this_string_length_prints_two) {
    auto r = runAot(kForOverThis);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, while_index_this_prints_six) {
    auto r = runAot(kIndexLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222, double_element_lambda_prints_five) {
    auto r = runAot(kDoubleElement);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

BEZEL_TEST(sema_extension_nullcond_return_subst_10222,
           string_element_loop_leaks_nothing) {
    auto r = runAotChecked(kLeakLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "890\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("LeakSanitizer") == std::string::npos);
}
