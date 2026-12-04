// Regression test for #10232 (§9.1 "Positional records" / §9.2 "Body
// records" / §22.7 "Constructors", v0.361).
//
// THE DEFECT. A body-only RECORD — no positional fields, no declared
// instance constructor — was still constructible with ARGUMENTS:
//
//   public record BoxI
//     public Value: int;
//   end BoxI;
//   class Program public static method Main(): int
//     var b := new BoxI(42);
//     Console.WriteLine($"{b.Value}");     // printed 42
//     return 0;
//   end Main; end Program;
//
// The record declares NO constructor, so there is none for `(int)` to bind
// to, yet the call type-checked clean and ran: the argument was stored into
// the record's storage. The zero-argument form on the SAME record was
// already rejected (#4059, v0.295) with "body records do not synthesize an
// implicit default constructor" — the argument form was simply not checked.
//
// THE RULE. §22.7 (v0.361) closes the question: "The rule is stated for
// the class kind: a record's construction surface is §9.1/§9.2's." §9.1
// generates a primary constructor "For each positional record" only, and
// §9.2 gives a body record only the constructors its body DECLARES. A
// body-only record that declares none therefore has NO constructor, and
// `new T(...)` matches none. §17.7 states the same rule for a builtin —
// "A builtin declaring no constructor ... admits no `new T(...)` at any
// argument list" — and says it holds "exactly as for an identically-shaped
// user record".
//
// THE FIX. `checkNewExprArgs`'s and `checkImportedNewExprArgs`'s
// `ctors.empty()` branch — the arm that decides the type has NO constructor
// — now rejects a record `new` that carries arguments. The zero-argument
// form keeps #4059's narrower behaviour (a record whose members carry
// initialisers, or a record with no instance storage at all, admits
// `new T()`), and the §9.5 `with`-clause carve-out is untouched.
//
// The row below is the issue's own repro, verbatim in shape. It is RED on
// the pre-fix compiler (the program compiles and runs, so there are no
// diagnostics to assert) and GREEN with the fix.

#include <cstdio>
#include <string>

#include "driver/Driver.hpp"
#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/driver_run_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff any diagnostic in `r` carries `sub` as a substring.
bool hasErrorMsg(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

}  // namespace

// ============================================================================
// The issue's repro: a body-only record that declares no constructor is
// constructed with one argument. Rejected: no constructor accepts `(int)`.
// The diagnostic names the two remedies — declare a constructor, or use
// `default(T)` for the zero value.
// ============================================================================
BEZEL_TEST(body_only_record_new_with_args_10232,
           body_record_with_args_new_rejected_spec_9_1) {
    auto r = runAot(
        "module M; "
        "public record BoxI10232 "
        "  public Value: int; "
        "end BoxI10232; "
        "public class Program "
        "  public static method Main(): int "
        "    var b := new BoxI10232(42); "
        "    Console.WriteLine($\"{b.Value}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMsg(r, "requires a declared constructor"));
    BEZEL_EXPECT_TRUE(hasErrorMsg(r, "implicit default constructor"));
    BEZEL_EXPECT_TRUE(hasErrorMsg(r, "default("));
    BEZEL_EXPECT_FALSE(r.ran);
}
