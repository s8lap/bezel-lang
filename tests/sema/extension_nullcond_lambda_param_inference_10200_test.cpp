// Sema — §7.5 / §26.5 rule 2 / §22.6 / §27.4 / #10200: the `?.` spelling of a
// call to a member of a GENERIC extension block must type the call's lambda
// argument exactly as the `.` spelling does.
//
// THE RULE. §7.5 (v0.361): `a?.m(args)` is `a.m(args)` when `a` is non-null.
// §26.5 step 2 binds the block-level type parameter (`E` of `extension
// Array<E>`) from the receiver's type, and §22.6 *Lambda-literal arguments*
// types the lambda's parameters from the candidate's SUBSTITUTED formal
// (§27.4), so `E` is `string` for an `Array<string>` receiver.
//
// THE DEFECT (#10200, MEASURED on the base r30-c1). The null-conditional
// resolver looked the extension member up without recording the receiver's
// binding on the `?.` callee, so the lambda's parameters stayed typed at the
// free `E`; the body read the placeholder and the program printed 0 instead of
// 12, exit 0, no diagnostic.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro.
const char* kGenericNullCond = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  var r := xs?.Two(10, lambda(e, u): int => e.Length + u);
  Console.WriteLine((r ?? 0).ToString());
  return 0; end Main; end Program;
)bzl";

// The issue's second spelling: the lambda returns its block-typed parameter.
const char* kGenericNullCondReturnsElement = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  var r := xs?.Two(10, lambda(e, u): string => e);
  Console.WriteLine(r ?? "none");
  return 0; end Main; end Program;
)bzl";

// A NULL receiver takes the null branch; the lambda never runs.
const char* kNullReceiver = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string>? := null;
  var r := xs?.Two(10, lambda(e, u): int => e.Length + u);
  Console.WriteLine((r ?? -1).ToString());
  return 0; end Main; end Program;
)bzl";

// A NON-generic member (no method-level type parameters) of a generic block.
const char* kNonGenericMember = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Apply(f: (E) -> int): int return f(this[0]); end Apply;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["abc"];
  var r := xs?.Apply(lambda(e): int => e.Length);
  Console.WriteLine((r ?? 0).ToString());
  return 0; end Main; end Program;
)bzl";

// The SAME call with EXPLICITLY typed lambda parameters (§27.4): the
// annotation `e: string` must agree with the SUBSTITUTED slot `E := string`.
// Base: rejected as "does not agree with the target function type's parameter
// slot" because the slot read the unsubstituted `E`.
const char* kTypedLambda = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  var r := xs?.Two(10, lambda(e: string, u: int): int => e.Length + u);
  Console.WriteLine((r ?? 0).ToString());
  return 0; end Main; end Program;
)bzl";

}  // namespace

BEZEL_TEST(sema_extension_nullcond_lambda_param_inference_10200,
           issue_repro_prints_twelve) {
    auto r = runAot(kGenericNullCond);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12\n");
}

BEZEL_TEST(sema_extension_nullcond_lambda_param_inference_10200,
           lambda_returning_block_typed_parameter) {
    auto r = runAot(kGenericNullCondReturnsElement);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ab\n");
}

BEZEL_TEST(sema_extension_nullcond_lambda_param_inference_10200,
           null_receiver_takes_the_null_branch) {
    auto r = runAot(kNullReceiver);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "-1\n");
}

BEZEL_TEST(sema_extension_nullcond_lambda_param_inference_10200,
           non_generic_member_of_generic_block) {
    auto r = runAot(kNonGenericMember);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\n");
}

BEZEL_TEST(sema_extension_nullcond_lambda_param_inference_10200,
           explicitly_typed_lambda_agrees_with_substituted_slot) {
    auto r = runAot(kTypedLambda);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12\n");
}
