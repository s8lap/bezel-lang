// Sema — §14.5 phase 2 / §26.5 / §22.6 / #10142: a generic extension method's
// un-annotated LAMBDA argument is typed by §14.5 phase 2 when the callee's
// name is overloaded ACROSS extension blocks, and when the call sits inside a
// GENERIC BODY.
//
// THE RULE. §14.5 (v0.361) *Interaction with overloading*: "Inference is per
// candidate and precedes applicability: each generic candidate infers against
// the call independently; a candidate whose inference fails is inapplicable and
// drops out." No name-uniqueness precondition is stated, and §26.5 rule 2 /
// §26.5.1 fix the CANDIDATE SET of an extension member: "extension members of
// the called name that match the call's arity and argument types, from blocks
// whose head matches R" — two equally-specific extensions are a compile error
// (§26.5 rule 4). §14.5 phase 1 binds "a parameter type that is a bare type
// parameter `X` … to the argument's static type", and phase 2 then
// "substitutes" the bindings into the lambda's function type and types the
// lambda's parameters, "if every parameter position of the lambda is then
// closed" — a type parameter of the ENCLOSING declaration is rigid, not free.
//
// THE DEFECT (#10142, MEASURED on the base r30-c1). The call-argument visitor
// in `ExprTC` (src/sema/ExprTypecheck_Exprs.cpp) stood phase 2 down whenever
// the callee's NAME was declared more than once
// (`isSoleNamedCandidate` / `calleeArityUnique2`), and whenever a binding
// named a type parameter in scope. So:
//
//   (a) two extension blocks over different generic heads, each declaring
//       `Two`, left the `Box<int>` receiver's call — which §26.5 rule 2
//       resolves to the `Box` block ALONE — with "cannot infer the type
//       argument `R`";
//
//   (b) a call inside a generic body, where the receiver's element type is
//       still a type parameter, was rejected the same way.
//
//   (c) a call inside a generic body whose phase-1 BINDING is a type BUILT
//       OVER a scope parameter (`Array<T>`) — the same refusal, one step
//       further: the binding is not the scope parameter itself but a
//       constructed type over one. §22.6's "closed" is "no FREE type
//       parameter", and a type parameter of the enclosing declaration is
//       rigid, not free — so `Array<T>` is closed too, and the two spellings
//       of one binding must reach the same typing.
//
// The ambiguous twin (two blocks over the SAME head) and the arity-
// distinguished twin (one block, two `Two`s of different arity) travel as
// conformance-corpus candidates; the first is REJECTED on base and on the tip,
// the second is admitted on the tip (the base rejected it).

#include <string>
#include <string_view>

#include "sema/ExprTypecheck.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The sema-only harness the neighbouring rejection rows use: parse, resolve
// types, typecheck expressions — the diagnostics are the result.
bezel::test::SemaResult parseSemaAll(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's shape (a), verbatim: the same method name in two extension
// blocks over DIFFERENT generic heads. The `Box<int>` receiver selects the
// `Box` block alone (§26.5 rule 2), and the `Pair<string>` receiver the
// `Pair` block.
const char* kOverloadedExtensionBlocks = R"bzl(module M;
import System;
import System.Collections.Generic;
record Box<T>(V: T);
record Pair<T>(A: T, B: T);
extension Box<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this.V, u); end Two;
end extension;
extension Pair<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this.B, u); end Two;
end extension;
public class Program public static method Main(): int
  var b := new Box<int>(7);
  var p := new Pair<string>("a", "xyz");
  Console.WriteLine(b.Two(10, lambda(e, u) => e + u).ToString());
  Console.WriteLine(p.Two(1, lambda(e, u) => e.Length + u).ToString()); return 0; end Main; end Program;
)bzl";

// The issue's shape (b), verbatim: the call sits inside a generic body whose
// receiver's element type is still a type parameter. Phase 1 fixes E = T and
// U = T, so phase 2 types the lambda at `(T, T)` and binds R = T.
const char* kGenericBodyCall = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program
  public static method Go<T>(xs: Array<T>, t: T): T
    return xs.Two(t, lambda(e, u) => e);
  end Go;
  public static method Main(): int
  var xs: Array<int> := [4,5];
  Console.WriteLine(Go<int>(xs, 9).ToString()); return 0; end Main; end Program;
)bzl";

// Shape (c): the phase-1 binding is a type BUILT OVER a scope parameter —
// `U := Array<T>` — so the lambda's parameter position is `Array<T>`, which is
// closed too (§22.6: closed = no FREE type parameter; the enclosing
// declaration's parameter is rigid, not free). The extension form.
const char* kConstructedScopeBinding = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program
  public static method Go<T>(xs: Array<T>, ts: Array<T>): T
    return xs.Two(ts, lambda(e, u) => e);
  end Go;
  public static method Main(): int
    var xs: Array<int> := [4, 5];
    var ts: Array<int> := [9, 9];
    Console.WriteLine(Go<int>(xs, ts).ToString()); return 0; end Main; end Program;
)bzl";

// Shape (c)'s CLASS-METHOD twin: the same rule, the same binding, without
// the extension (the §14.5 rule is the generic method's).
const char* kConstructedScopeBindingClassMethod = R"bzl(module M;
import System;
import System.Collections.Generic;
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R return f(v); end Wrap2;
end Util;
public class Program
  public static method Go<T>(xs: Array<T>): T
    return Util.Wrap2(xs, lambda(a) => a[0]);
  end Go;
  public static method Main(): int
    var xs: Array<int> := [42, 5];
    Console.WriteLine(Go<int>(xs).ToString()); return 0; end Main; end Program;
)bzl";

// The MIRROR: a genuinely AMBIGUOUS overload set must still be rejected. Two
// extension blocks over the SAME head (`extension Box<E>` twice), each
// declaring `Two` — §26.5 rule 4 fires ("2 extensions are equally specific for
// this receiver") and the call resolves to NO candidate, so §14.5 phase 2 has
// nothing to type the lambda against. Unchanged on the base and on the tip.
const char* kAmbiguousSameHead = R"bzl(module M;
import System;
import System.Collections.Generic;
record Box<T>(V: T);
extension Box<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this.V, u); end Two;
end extension;
extension Box<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this.V, u); end Two;
end extension;
public class Program public static method Main(): int
  var b := new Box<int>(7);
  Console.WriteLine(b.Two(10, lambda(e, u) => e + u).ToString()); return 0; end Main; end Program;
)bzl";

}  // namespace

// ROW 1 — the issue's shape (a). Base: rejected, "cannot infer the type
// argument `R` of `Two`'s call" at both calls. Fixed: "17" and "4".
BEZEL_TEST(sema_extension_generic_lambda_inference_10142,
           issue_repro_same_name_in_two_extension_blocks) {
    auto r = runAot(kOverloadedExtensionBlocks);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "17\n4\n");
}

// ROW 2 — the issue's shape (b). Base: rejected, "cannot infer the type
// argument `R` of `Two`'s call". Fixed: "4".
BEZEL_TEST(sema_extension_generic_lambda_inference_10142,
           issue_repro_call_inside_generic_body) {
    auto r = runAot(kGenericBodyCall);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n");
}

// ROW 3 — the ASan / leak leg over a loop of 200 calls (the neighbouring rows'
// recipe: a leak repro that runs once can hide under the sanitizer's noise).
// Base: rejected, so the row is red there too. Fixed: "800" and no leak.
BEZEL_TEST(sema_extension_generic_lambda_inference_10142,
           generic_body_call_leaks_nothing_over_a_loop) {
    auto r = runAotChecked(R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
public class Program
  public static method Go<T>(xs: Array<T>, t: T): T
    return xs.Two(t, lambda(e, u) => e);
  end Go;
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      var xs: Array<int> := [4, 5];
      total := total + Go<int>(xs, 9);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations × the first element of `[4, 5]` = 800.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// ROW 4 — shape (c): the phase-1 binding is a type BUILT OVER a scope
// parameter (`U := Array<T>`). Base: rejected, "cannot infer the type
// argument `R` of `Two`'s call". Fixed: "4".
BEZEL_TEST(sema_extension_generic_lambda_inference_10142,
           generic_body_call_with_constructed_scope_binding) {
    auto r = runAot(kConstructedScopeBinding);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n");
}

// ROW 5 — shape (c)'s class-method twin (the §14.5 rule is the generic
// method's, not the extension's). Base: rejected, "cannot infer the type
// argument `R` of `Wrap2`'s call". Fixed: "42".
BEZEL_TEST(sema_extension_generic_lambda_inference_10142,
           generic_body_call_with_constructed_scope_binding_class_method) {
    auto r = runAot(kConstructedScopeBindingClassMethod);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n");
}

// ROW 6 — THE MIRROR: a genuinely ambiguous overload set is still REJECTED,
// with §26.5 rule 4's ambiguity diagnostic naming the two equally-specific
// blocks. This row is GREEN on the base as well (the base rejects it too): it
// pins that the fix did not turn the ambiguity into a silent pick.
BEZEL_TEST(sema_extension_generic_lambda_inference_10142,
           ambiguous_same_head_extension_set_is_still_rejected) {
    auto r = parseSemaAll(kAmbiguousSameHead);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("ambiguous extension member") != std::string::npos &&
            d.message.find("Two") != std::string::npos &&
            d.message.find("§26.5 rule 4") != std::string::npos)
            found = true;
    }
    BEZEL_EXPECT_TRUE(found);
}
