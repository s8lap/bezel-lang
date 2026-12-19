// RUN: %bezelc -c -o %t.lib.o %S/xmod_phase3_heterogeneous_literal_10832_lib.bzl
// RUN: %not %bezelc -c %s --import %t.lib.o 2>&1 | FileCheck %s
//
// (`%S` = this test file's directory, so the first RUN line builds the
// dependency artifact the second imports. `%not` = LLVM's exit-status
// inverter; the compile is expected to fail — see tests/lit/README.md.)
//
// Issue #10832 / §14.5 phase 3 (v0.363) / §2.8.2 clause 2 (v0.363) — the
// IMPORTED channel runs §14.5 phase 3's heterogeneous-collection-literal
// inference check, and reports it in the LOCAL channel's exact words.
//
// §14.5 (v0.363) phase 3: a type argument that no argument binds is a
// compile error, and a collection literal at a T-mentioning argument position
// whose elements do not all share a single DETERMINED type can neither BIND T
// nor be safely coerced against it. §2.8.2 (v0.361) clause 2: "An external
// instantiation behaves identically to a same-module instantiation of the
// same generic at the same arguments" — so the imported call is judged by the
// same rule, and names it in the same words.
//
// The literal `["a", 1]` is HETEROGENEOUS (a `string` element and an `int`
// element), so it neither binds T nor can be coerced against it.
//
// BEFORE THE FIX, the importer reported the §5.1 ELEMENT report — "the
// collection-literal element has a type that is not implicitly convertible to
// the target type (§5.1)" — because the imported channel had no phase-3 check
// of its own. The one-module twin's report is pinned by the gtest row
// tests/module/imported_generic_heterogeneous_literal_10832_xmod_test.cpp.
module AppP3Lit10832;
import LibP3Lit10832;

public class ProgramP3Lit10832
  public static method Main(): int
    Console.WriteLine(Q10832.K(["a", 1], 2));
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot infer the type argument `T` of `K`'s call — phase 3 of §14.5: a collection literal at a T-mentioning argument position has elements that do not all share a single determined type, so it cannot safely bind or be coerced against `T` (§14.5, §15.4, v0.307)
    return 0;
  end Main;
end ProgramP3Lit10832;
