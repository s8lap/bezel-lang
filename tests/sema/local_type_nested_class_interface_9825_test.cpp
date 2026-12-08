// Regression test for §21.10 + §11.6 + §14.2: a class NESTED in a
// method-LOCAL record converts to the interface it lists (sema, v0.361).
//
// THE GOVERNING RULE. §21.10 "Local type declarations" (v0.361): "A local
// record's own body may itself contain §11.6 nested member types, which follow
// their own rules" — and §11.6's rules for a nested type are the ones a
// nested type of a MODULE-LEVEL type already follows: the type that declares
// it is its enclosing type, and §14.2 rule 1 makes a class that lists an
// interface in its inheritance clause CONFORM to it ("a class that lists I in
// its inheritance clause conforms to I"). §5.1's conversion walk reads that
// conformance off the class's own base list, so the conversion must be
// admitted wherever the declaration is.
//
// THE DEFECT (#9825). Sema records a type's base/interface list in
// `resolveTypeDecl` (`src/sema/TypeResolution_Names.cpp`): the resolved
// `TypeRef`s go onto that type's `TypeSymbol` (`baseTypes` / `baseTypeRefs`).
// `resolveTypeDecl` finds the `TypeSymbol` by scanning
// `ctx_.module()->children` and then `currentOuterType_->members` for the
// `NestedTypeSymbol` whose `type->decl` is the declaration being resolved.
//
// A §21.10 LOCAL type never opens a `resolveTypeDecl` — its body is walked in
// `resolveTypesInStmt`'s local-type arm — so `currentOuterType_` is the type
// whose body DECLARES the local type, never the local type itself, and
// NEITHER scan reaches a type nested inside the local type. The nested type's
// `TypeSymbol` was therefore never found, its base list stayed EMPTY, and the
// nested class conformed to NOTHING: the §5.1 conversion walk found no
// interface and the program was REJECTED with "the returned value has a type
// that is not implicitly convertible to the target type (§5.1)". The same
// declaration nested in a TOP-LEVEL record goes through `resolveTypeDecl`, so
// its symbol IS found and the very same program compiles and prints 9.
//
// MEASURED on the base (bezelc built in this lane worktree at bd1506a31, the
// `r30-c1` tip): row 1 REJECTED with that diagnostic (compile rc 1); the
// top-level control compiled and printed 9. A temporary instrumentation in
// `resolveTypeDecl` printed "NO tsym for type `Sq` (kind 0),
// currentOuterType_=Program" — the nested class's symbol was not found, and
// the enclosing type it was resolved against was the DECLARING class.
//
// THE FIX. In the local-type arm's member walk, a NESTED type member is
// resolved with `currentOuterType_` = the local type — the local type IS the
// enclosing type of the types it declares — and the previous value is
// restored immediately. `resolveTypeDecl`'s OWN recovery then finds the
// nested type's `TypeSymbol`, so the base/interface list is recorded exactly
// as it is for every other nested type. The local type's other members are
// still resolved with `currentOuterType_` = the declaring type, so fix #6401's
// accessibility rule ("the `private` members of the type declaring it count
// as accessible") is untouched.
//
// ORACLE. runAot / runAotChecked (the real AOT path) on both rows. Row 1 is
// the issue's program VERBATIM; row 2 is the same shape looped 200 times
// under the checked path (ASan over the generated module plus
// LeakSanitizer at exit), because a one-shot leak repro can hide under the
// sanitizer's noise and the interface box is a heap object per iteration.
//
// The rows below are RED on the base: the program does not compile there, so
// `r.ran` is false and the rows fail.

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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

// THE ISSUE'S REPRO, VERBATIM (#9825). A class nested in a method-LOCAL
// record, listing an interface, converted to that interface.
//
// RED WITHOUT THE FIX: on the base compiler the program is REJECTED at the
// return ("the returned value has a type that is not implicitly convertible to
// the target type (§5.1)"), so the program never runs and `r.ran` is false.
BEZEL_TEST(local_type_nested_class_interface_9825,
           spec_14_2_local_record_nested_class_converts_to_its_interface) {
    auto r = runAot(R"bzl(module P;
import System;
public interface IShape
  method Area(): int;
end IShape;
public class Program
  public static method Main(): int
    record LR(K: int)
      private class Sq: IShape
        public constructor() end constructor;
        public method Area(): int => 9;
      end Sq;
      public method Make(): owned IShape
        return new Sq();
      end Make;
    end LR;
    var lr := new LR(1);
    using var s := lr.Make();
    Console.WriteLine(s.Area());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("9\n"));
}

// THE LEAK BOUNDARY CONTROL — the same conversion, 200 times.
//
// The interface box is a heap object per iteration, so a per-iteration leak
// would show up as 200 leaked allocations rather than hiding under the
// sanitizer's noise. The row runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit) and asserts the program's
// output, its exit code, and that neither sanitizer reported anything.
//
// This is the suite's boundary control (lane contract §7): the conformance
// corpus cannot express the 200-iteration leak check. It is RED under a
// plausible wrong fix — one that admitted the conversion by recording the
// interface list on a COPY of the nested type's symbol, leaving the real one
// empty — because the copy would not be the type the program allocates.
BEZEL_TEST(local_type_nested_class_interface_9825,
           spec_28_9_local_record_nested_class_interface_box_is_released) {
    auto r = runAotChecked(R"bzl(module P;
import System;
public interface IShape
  method Area(): int;
end IShape;
public class Program
  public static method Main(): int
    record LR(K: int)
      private class Sq: IShape
        public constructor() end constructor;
        public method Area(): int => 9;
      end Sq;
      public method Make(): owned IShape
        return new Sq();
      end Make;
    end LR;
    var total := 0;
    for var i in 0..<200 do
      var lr := new LR(i);
      using var s := lr.Make();
      total := total + s.Area();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1800\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

}  // namespace
