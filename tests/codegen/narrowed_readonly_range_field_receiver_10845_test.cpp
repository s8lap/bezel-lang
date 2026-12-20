// Regression test for issue #10845 — a §7.4-NARROWED `readonly` FIELD of type
// `Range<T>?`, read through a member access, must NOT crash the compiler.
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.363) ────────────────────────────────
//
// spec §7.4 "Member access on nullable values": "Member access, method calls,
//   and indexing on a nullable value are compile errors unless the compiler
//   has narrowed it to non-null" — and §7.4's narrowing scope: "Narrowing
//   applies to locals — and `readonly` fields — only". A `readonly` field
//   therefore IS narrowable, and the narrowed read is the legal spelling.
// spec §22.6: "a read of a binding §7.4 has narrowed non-null is of its
//   non-nullable type" — so the read yields the Range, not a nullable
//   carrier.
// spec §16.3 / stdlib §9.8: `Range<T>` declares the arity-0 properties
//   `Start` / `End` (typed `T?` — "a null endpoint indicates the range is
//   open-ended on that side"), `Step` (long), `IsEndInclusive`, `IsOpenEnded`
//   and `IsEmpty` (bool), plus `Contains` and `ToString`.
// spec §17.4 / §7.2: a nullable VALUE type (`Range<T>?` is one — the Range is
//   a nullable value-struct builtin, #2763) lowers to the TAGGED
//   `{i8 hasValue; {i64,i64,i64,i8}}` CARRIER, so a read of a narrowed
//   binding still loads the carrier while every consumer wants the PAYLOAD.
//
// ─── THE DEFECT (MEASURED on the base r30-c1 @ 6714958fc) ──────────────────
//
// `ExprTC::resolveMemberAccess`'s `publishNarrowedRangeRead` published the
// §7.4-NARROWED read of a nullable `Range<T>?` receiver ONLY for an
// IDENTIFIER receiver that resolves to a LOCAL or a PARAMETER:
//
//     auto* tid = dynamic_cast<const ast::IdentifierExpr*>(target);
//     if (!tid || ...) return;
//     Symbol* tsym = lookupName(tid->name);
//     if (!tsym || !(dynamic_cast<LocalSymbol*>(tsym) ||
//                    dynamic_cast<ParameterSymbol*>(tsym))) return;
//
// §7.4 narrows `readonly` FIELDS as well as locals, and a field read is
// NEVER an identifier — it is a `MemberAccessExpr` (`b.r`) or, in the
// declaring type's own body, a BARE identifier that resolves to the FIELD
// (`r`, the implicit-`this` spelling). Both spellings DECLINED the publish,
// so the `{i8 hasValue; {i64,i64,i64,i8}}` CARRIER the field still loads
// reached the Range member lowering, which read the CARRIER's fields as the
// Range's four — the carrier's field 2 is out of range for the payload's
// four fields, and `llvm::ExtractValueInst::Create` SIGSEGVs the compiler
// (exit 139). The same signature #8211 recorded for the span family.
//
// MEASURED on the base, EVERY Range member over a narrowed `readonly
// Range<int>?` field crashed the compiler: `.Start`, `.End`, `.Step`,
// `.IsEmpty`, `.IsOpenEnded`, `.IsEndInclusive`, `.ToString()` and
// `.Contains()`.
//
// THE FIX (sema, one publisher, §6842 / #8211 / #10710 / #10794's
// precedent). §7.4's member-access gate ALREADY admits the narrowed
// `readonly`-field read (it consults the readonly-field narrowing fact), so
// the gate now PUBLISHES that read through `SemaContext::markNarrowedValueRead`,
// the #6674 mechanism, and codegen's ONE central unwrap (`Emitter::lowerExpr`)
// extracts the payload for every consumer — the member read, the method-call
// receiver and the indexer — instead of each lowering site repeating the
// unwrap.
//
// SOUNDNESS: the publish happens ONLY where the narrowing FACT holds (the
// same readonly-field fact the gate consults), so the un-narrowed read is
// still REFUSED by §7.4's gate, and a mutable field — never narrowable —
// is still refused. Those refusals are the corpus candidates, not gtest rows
// (they are green on the base, so a gtest row would pin nothing).
//
// The oracle is the program's OUTPUT, not "it did not crash": a crash fix
// that only avoided the crash would pass a weaker assertion.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;
using bezel::test::ModuleSource;

namespace {

// The class under test: a `readonly` field of a nullable `Range<int>?`.
const char kBox[] =
    "module M; "
    "public class Box "
    "  public readonly r: Range<int>? := 1..4; "
    "  public constructor() "
    "  end constructor; "
    "end Box; ";

// The `Main` body under test, wrapped in the module above.
std::string prog(const std::string& body) {
    return std::string(kBox) +
           "class C "
           "  public static method Main(): int "
           "    " + body +
           "    return 0; "
           "  end Main; "
           "end C;";
}

// The `Range<T>` value's own text — stdlib §9.8's ToString shape. Pinned so
// a row that "prints something" cannot pass.
const char kRangeText[] =
    "Range(Start: 1, End: 4, Step: 1, IsEndInclusive: True, IsOpenEnded: "
    "False, IsEmpty: False)\n";

}  // namespace

// ===========================================================================
// T1 — THE PIN. The issue's own repro: a `readonly Range<int>?` field,
// narrowed by §7.4, read through a member access. Pre-fix: bezelc died with
// SIGSEGV (exit 139) while compiling this program.
// per §7.4 / §22.6 / §16.3 / stdlib §9.8, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           issue_repro_10845_narrowed_readonly_range_field_start_end) {
    auto r = runAotChecked(prog(
        "var b := new Box(); "
        "if b.r <> null then "
        "  Console.WriteLine(b.r.Start ?? -1); "
        "  Console.WriteLine(b.r.End ?? -1); "
        "end; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("1\n4\n"), r.stdoutText);
}

// ===========================================================================
// T2 — the SIBLING members over the same narrowed receiver. `Start` / `End`
// are the two members #6798's sema arm types; the other four §9.8
// properties have no arm, so they fell through to the ordinary member
// lookup — and every one of them reached the same carrier and crashed the
// compiler the same way.
// per stdlib §9.8 / §7.4 / §22.6, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           narrowed_readonly_range_field_sibling_members_spec_9_8) {
    auto r = runAot(prog(
        "var b := new Box(); "
        "if b.r <> null then "
        "  Console.WriteLine(b.r.Step); "
        "  Console.WriteLine(b.r.IsEmpty); "
        "  Console.WriteLine(b.r.IsOpenEnded); "
        "  Console.WriteLine(b.r.IsEndInclusive); "
        "end; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("1\nFalse\nFalse\nTrue\n"), r.stdoutText);
}

// ===========================================================================
// T3 — the METHOD-CALL receiver over the same narrowed field: `ToString` and
// `Contains`. The receiver is spilled into a Range slot, so the carrier
// reached the call lowering too.
// per stdlib §9.8 / §7.4 / §22.6, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           narrowed_readonly_range_field_method_receiver_spec_9_8) {
    auto r = runAot(prog(
        "var b := new Box(); "
        "if b.r <> null then "
        "  Console.WriteLine(b.r.ToString()); "
        "  Console.WriteLine(b.r.Contains(3)); "
        "end; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string(kRangeText) + "True\n", r.stdoutText);
}

// ===========================================================================
// T4 — the IMPLICIT-`this` spelling: the bare `readonly` field identifier
// inside the declaring type's own body. The receiver is an IDENTIFIER here
// (not a `MemberAccessExpr`), but it resolves to the FIELD, not to a local
// or a parameter — the second spelling #10794's publisher declined.
// per §7.4 / §22.6 / stdlib §9.8, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           narrowed_readonly_range_field_implicit_this_spec_7_4) {
    auto r = runAotChecked(
        "module M; "
        "public class Box "
        "  public readonly r: Range<int>? := 1..4; "
        "  public constructor() "
        "  end constructor; "
        "  public method Show(): int "
        "    if r <> null then "
        "      Console.WriteLine(r.Start ?? -1); "
        "      Console.WriteLine(r.End ?? -1); "
        "    end; "
        "    return 0; "
        "  end Show; "
        "end Box; "
        "class C "
        "  public static method Main(): int "
        "    var b := new Box(); "
        "    return b.Show(); "
        "  end Main; "
        "end C; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("1\n4\n"), r.stdoutText);
}

// ===========================================================================
// T5 — the STATIC `readonly` field spelling (`Box.r`): the same field, read
// through a type name rather than through an instance. §7.4's readonly-field
// narrowing admits the static form too.
// per §7.4 / §22.6 / stdlib §9.8, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           narrowed_static_readonly_range_field_spec_7_4) {
    auto r = runAot(
        "module M; "
        "public class Box "
        "  public static readonly r: Range<int>? := 1..4; "
        "  public constructor() "
        "  end constructor; "
        "end Box; "
        "class C "
        "  public static method Main(): int "
        "    if Box.r <> null then "
        "      Console.WriteLine(Box.r.Start ?? -1); "
        "      Console.WriteLine(Box.r.End ?? -1); "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end C; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("1\n4\n"), r.stdoutText);
}

// ===========================================================================
// T6 — the 200-iteration leg: the narrowed read is looped, so a per-iteration
// leak (or a per-iteration wrong value) is not a one-shot the leak oracle
// could miss. The sum makes every iteration's answer observable.
// per §7.4 / §22.6 / §28.9, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           narrowed_readonly_range_field_loop_is_clean_spec_28_9) {
    auto r = runAotChecked(prog(
        "var b := new Box(); "
        "var n: int := 0; "
        "for var i in 0..<200 do "
        "  if b.r <> null then "
        "    n := n + (b.r.Start ?? -1); "
        "  end; "
        "end; "
        "Console.WriteLine(n); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("200\n"), r.stdoutText);
}

// ===========================================================================
// T7 — across a MODULE BOUNDARY: the narrowed `readonly`-field read in the
// importing module, over a `readonly Range<int>?` field declared in the
// imported one. The import boundary re-parses the library's body, so the
// publish must survive the module load (the #6674 mechanism is carried by
// every re-parse path).
// per §7.4 / §22.6 / §2.8.3, v0.363.
// ===========================================================================
BEZEL_TEST(codegen_narrowed_readonly_range_field_receiver_10845,
           narrowed_readonly_range_field_across_modules_spec_2_8_3) {
    const char kLib[] =
        "module Lib; "
        "public class Provider "
        "  public readonly r: Range<int>? := 1..4; "
        "  public constructor() "
        "  end constructor; "
        "end Provider;";
    std::string app =
        "module App; import Lib; "
        "public class Program "
        "  public static method Main(): int "
        "    var p := new Provider(); "
        "    if p.r <> null then "
        "      Console.WriteLine(p.r.Start ?? -1); "
        "      Console.WriteLine(p.r.End ?? -1); "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotModules({ModuleSource{"Lib", kLib}, ModuleSource{"App", app}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("1\n4\n"), r.stdoutText);
}
