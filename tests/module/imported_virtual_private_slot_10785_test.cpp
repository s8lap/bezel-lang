// Regression test for issue #10785 — a NON-EXPORTED (private) VIRTUAL member
// of an IMPORTED class SHIFTED the importer's reconstructed vtable, so every
// later slot was off by one: the consumer's call reached the WRONG method
// (the private one) or read a pointer as an int.
//
// THE DEFECT, MEASURED on the pre-fix tree (r30-c1 @ 7c2bb4211), two modules
// and a real `bezelc -c` + `bezelc --import`:
//
//   // lib.bzl
//   module OverloadLib;
//   public class Q
//     private virtual method Priv(): int   return 999;     end Priv;
//     public virtual method Priv(x: int): int   return x * 2;   end Priv;
//     public virtual method Priv(y: string): int   return y.Length; end Priv;
//   end Q;
//
//   // app.bzl
//   module OverloadApp; import System; import OverloadLib;
//   public class Program
//     public static method Main(): int
//       var q := new OverloadLib.Q();
//       Console.WriteLine("v1=" + q.Priv(21).ToString());
//       Console.WriteLine("v2=" + q.Priv("abc").ToString());
//       return 0;
//     end Main;
//   end Program;
//
//   imported      : v1=999   v2=<an address>   <- the PRIVATE body, then garbage
//   same-module   : v1=42    v2=3               <- the twin, the correct answer
//
// (`v2` is the string POINTER read as the int parameter of the next slot, so
// it is an address: 4945856 in this lane's build, 4945792 in a scratch build
// of the same base — the STABLE part of the pre-fix answer is `v1=999`.)
//
// WHY. A vtable slot's POSITION is fixed by DECLARATION ORDER, not by §13's
// exported surface — the same rule #2456 applies to §22.8's instance layout
// ("a non-static instance field occupies a slot in the class's PHYSICAL layout
// regardless of its §13 visibility"). `Emitter::buildVtable`
// (src/codegen/LlvmBackend_Setup.cpp) numbers a class's virtual members in
// `t->members` order; the exporter ran it over ALL of them, while the
// importer rebuilt the very list from the wire — where §13.1's exported
// surface (public/protected) had DROPPED every private/internal member. The
// exporter's slot list therefore held one entry more than the importer's, and
// every slot after the hidden virtual was off by one:
//
//   slot | exporter (`vt$OverloadLib.Q`) | importer (reconstructed)
//   -----+-----------------------------+---------------------------
//     6  | `Priv()`   (private)         | `Priv(int)`
//     7  | `Priv(int)`                  | `Priv(string)`
//     8  | `Priv(string)`               | —
//
// The importer's `vtableSlot_` is the index it READS from the exporter's
// array, so `Priv(21)` read slot 6 (the private `Priv()`) and `Priv("abc")`
// read slot 7 (the int overload), whose parameter the string pointer was read
// as.
//
// THE FIX ships the class's non-exported VIRTUAL members as signature-only
// stubs, with their §13 visibility UNCHANGED (`private`/`internal`), so the
// importer reconstructs the SAME member list and `buildVtable` — the one place
// the numbering lives — assigns the SAME slots. §2.8.2's definition-site
// clause sanctions the carriage ("internal declarations so carried do not
// become visible to the consumer's source (visibility is unchanged)"), the
// same pattern the generic class's private-method stubs (#695) already use,
// and the consumer's source still cannot NAME the member (§13.1: the
// visibility filter reads the imported symbol's own visibility — MEASURED: a
// consumer's call to an imported private member is still rejected).
//
// A HIDDEN-TYPED hidden virtual: a signature that names a NON-EXPORTED type
// is not reconstructible by the importer (shipping it refused the WHOLE
// import), so such a member crosses as a SLOT PLACEHOLDER instead — its place
// in the member list reserves the slot, and the importer fills that slot with
// the EXPORTER's implementation, declared under the exporter's own linkage
// name with an opaque type (§2.8.2: a non-exported member's implementation
// stays the exporter's). ROWS 7-9 below are that shape.
//
// THE DOCUMENTS REQUIRE.
//   * spec §2.8.3 rule 4 (v0.363): one runtime type identity — the program
//     runs the same whichever artifact declared the class, so the cross-module
//     answer and the same-module answer must be the same VALUE.
//   * spec §12.1 (v0.363): a `virtual` member is dispatched through the
//     vtable, and §12.1's override-matching rule requires an override to
//     repeat the base member's VISIBILITY. A hidden virtual is overridden only
//     where §11.6 / the module make it visible (v0.365, #10839), and then the
//     override DISPATCHES; an importer's class cannot see it. The hidden
//     virtual still holds a REAL slot; dropping it would trade a wrong body for
//     a null call.
//   * spec §13.1 (v0.363): a `private`/`internal` member is not part of the
//     exported surface — it must stay uncallable from the consumer's source.
//
// THE ORACLE. `runAotModules` — a real `-c` library object and an `--import`
// app, compiled, linked and run; the rows assert the EXACT stdout and the
// exit code. The leak row uses `runAotModulesChecked` (ASan/LSan) over 201
// iterations, so a wrong slot that also leaked could not hide.
//
// EVERY ROW IS RUN BOTH WAYS: the cross-module pair and the SAME-MODULE twin
// (the same declarations in one compilation unit) must print the same thing —
// that is §2.8.3 rule 4 stated as an oracle.
//
// EVERY ROW IS RED WITHOUT THE FIX. Each shape carries a non-exported VIRTUAL
// member, so the pre-fix importer numbers the slots one short and the
// consumer's call lands on the wrong body (or past the end of the vtable).
// The pre-fix values are named row by row below.
//
// The probe directories hold the full matrices and the corpus candidates:
// `/var/tmp/bezel-scratch/r47-m81-10785/probes/`,
// `/var/tmp/bezel-scratch/r47-fx-10785b/probes/`.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The library module: the class under test. `body` is the class declaration
// (and any interface it implements).
std::string lib(const std::string& body) {
    return "module OverloadLib;\n" + body;
}

// The importing application: `calls` is the sequence of Console.WriteLine
// statements of its Main, and `extra` the declarations it needs before them.
std::string app(const std::string& extra, const std::string& calls) {
    return "module OverloadApp;\n"
           "import System;\n"
           "import OverloadLib;\n" + extra +
           "public class Program\n"
           "  public static method Main(): int\n" + calls +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The SAME-MODULE twin: the same declarations in ONE compilation unit, with
// the calls unqualified. §2.8.3 rule 4: the two must agree.
std::string twin(const std::string& body, const std::string& extra,
                 const std::string& calls) {
    return "module OverloadLib;\n"
           "import System;\n" + body + extra +
           "public class Program\n"
           "  public static method Main(): int\n" + calls +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// Run the shape BOTH ways and assert the two agree and equal `expected`.
void bothWays(const std::string& body, const std::string& extra,
              const std::string& crossCalls, const std::string& twinCalls,
              const std::string& expected) {
    std::vector<ModuleSource> mods;
    mods.push_back({"OverloadLib", lib(body)});
    mods.push_back({"OverloadApp", app(extra, crossCalls)});
    JitResult cross = bezel::test::runAotModules(mods, "OverloadApp");
    ranWith(cross, expected);

    std::vector<ModuleSource> one;
    one.push_back({"OverloadLib", twin(body, extra, twinCalls)});
    JitResult same = bezel::test::runAotModules(one, "OverloadLib");
    ranWith(same, expected);
}

// The class of the ISSUE'S REPRO — the private virtual declared BEFORE the
// exported overloads.
const char kPrivateBefore[] =
    "public class Q\n"
    "  private virtual method Priv(): int\n"
    "    return 999;\n"
    "  end Priv;\n"
    "  public virtual method Priv(x: int): int\n"
    "    return x * 2;\n"
    "  end Priv;\n"
    "  public virtual method Priv(y: string): int\n"
    "    return y.Length;\n"
    "  end Priv;\n"
    "end Q;\n";

}  // namespace

// ROW 1 — THE ISSUE'S REPRO.
//
// RED without the fix: the consumer's `Priv(21)` reached the PRIVATE body's
// slot (`v1=999`, where the single-module twin prints `v1=42`) and
// `Priv("abc")` read the string pointer as the int parameter of the next
// slot (`v2` was the string pointer read as an int — an address, so it
// varies; the twin prints `v2=3`).
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_private_virtual_does_not_shift_the_vtable_slots_spec_2_8_3) {
    bothWays(kPrivateBefore, "",
             "    var q := new OverloadLib.Q();\n"
             "    Console.WriteLine(\"v1=\" + q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"v2=\" + q.Priv(\"abc\").ToString());\n",
             "    var q := new Q();\n"
             "    Console.WriteLine(\"v1=\" + q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"v2=\" + q.Priv(\"abc\").ToString());\n",
             "v1=42\nv2=3\n");
}

// ROW 2 — the private virtual declared BETWEEN two exported overloads: the
// overload AFTER it is the one that shifts.
//
// RED without the fix: `v1=42` (the first overload is still at its own slot)
// and `v2=999` — the `string` overload reached the PRIVATE body's slot.
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_private_virtual_between_overloads_keeps_later_slots_spec_2_8_3) {
    const char body[] =
        "public class Q\n"
        "  public virtual method Priv(x: int): int\n"
        "    return x * 2;\n"
        "  end Priv;\n"
        "  private virtual method Hidden(): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public virtual method Priv(y: string): int\n"
        "    return y.Length;\n"
        "  end Priv;\n"
        "end Q;\n";
    bothWays(body, "",
             "    var q := new OverloadLib.Q();\n"
             "    Console.WriteLine(\"v1=\" + q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"v2=\" + q.Priv(\"abc\").ToString());\n",
             "    var q := new Q();\n"
             "    Console.WriteLine(\"v1=\" + q.Priv(21).ToString());\n"
             "    Console.WriteLine(\"v2=\" + q.Priv(\"abc\").ToString());\n",
             "v1=42\nv2=3\n");
}

// ROW 3 — the private virtual declared AFTER the exported overloads, with a
// DERIVED class in the importing module.
//
// The private virtual's own slot is the LAST one here, so nothing the
// consumer calls directly shifts; what shifts is the DERIVED class's own
// virtual, which the importer appends to the base's (short) slot list and
// which then lands ON the private virtual's slot.
//
// RED without the fix: the exporter's `this.Hidden()` (a virtual call on
// `this`) read the DERIVED class's own `Own` body — `h=7`, where the
// single-module twin prints `h=999`.
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_private_virtual_after_overloads_keeps_the_derived_slots_spec_2_8_3) {
    const char body[] =
        "public class Q\n"
        "  public virtual method P(x: int): int\n"
        "    return x * 2;\n"
        "  end P;\n"
        "  private virtual method Hidden(): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public method UseHidden(): int\n"
        "    return this.Hidden();\n"
        "  end UseHidden;\n"
        "end Q;\n";
    const char derived[] =
        "public class D: OverloadLib.Q\n"
        "  public virtual method Own(): int\n"
        "    return 7;\n"
        "  end Own;\n"
        "end D;\n";
    bothWays(body, derived,
             "    var d := new D();\n"
             "    var q: OverloadLib.Q := d;\n"
             "    Console.WriteLine(\"h=\" + q.UseHidden().ToString());\n",
             "    var d := new D();\n"
             "    var q: Q := d;\n"
             "    Console.WriteLine(\"h=\" + q.UseHidden().ToString());\n",
             "h=999\n");
}

// ROW 4 — a DERIVED class in the importing module overriding a PUBLIC virtual
// that comes AFTER a private one.
//
// RED without the fix: the exporter's own `this.P(21)` (a virtual call on
// `this`) read the slot the EXPORTER numbers for `P` — but the importer's
// derived vtable had one entry fewer, so the read ran PAST the end of the
// derived class's vtable array (`cp=<garbage>`; the program crashed in the
// pre-fix run), where the single-module twin prints `cp=21`.
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_derived_override_after_a_private_virtual_spec_2_8_3) {
    const char body[] =
        "public class Q\n"
        "  private virtual method Hidden(): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public virtual method P(x: int): int\n"
        "    return x * 2;\n"
        "  end P;\n"
        "  public method CallP(): int\n"
        "    return this.P(21);\n"
        "  end CallP;\n"
        "end Q;\n";
    const char derived[] =
        "public class D: OverloadLib.Q\n"
        "  public override method P(x: int): int\n"
        "    return 21;\n"
        "  end P;\n"
        "end D;\n";
    bothWays(body, derived,
             "    var d := new D();\n"
             "    var q: OverloadLib.Q := d;\n"
             "    Console.WriteLine(\"cp=\" + q.CallP().ToString());\n",
             "    var d := new D();\n"
             "    var q: Q := d;\n"
             "    Console.WriteLine(\"cp=\" + q.CallP().ToString());\n",
             "cp=21\n");
}

// ROW 5 — an INTERFACE-dispatched call, beside a shifted class virtual.
//
// The interface dispatch goes through the ITABLE (indexed by the interface's
// own declaration order), so it must be unaffected by the class's vtable —
// and it is: the row pins that the interface call still reaches the
// implementing body while the class's own virtual calls reach their own.
//
// RED without the fix: the class's `P(21)` reached the PRIVATE body's slot
// (`v=999`, where the single-module twin prints `v=42`); the interface call
// printed `i=5` on both arms.
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_interface_dispatch_is_unaffected_by_the_private_virtual_spec_2_8_3) {
    const char body[] =
        "public interface IShape\n"
        "  method Size(): int;\n"
        "end IShape;\n"
        "public class Q: IShape\n"
        "  private virtual method Hidden(): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public virtual method P(x: int): int\n"
        "    return x * 2;\n"
        "  end P;\n"
        "  public method Size(): int\n"
        "    return 5;\n"
        "  end Size;\n"
        "end Q;\n";
    bothWays(body, "",
             "    var q := new OverloadLib.Q();\n"
             "    var s: OverloadLib.IShape := q;\n"
             "    Console.WriteLine(\"i=\" + s.Size().ToString());\n"
             "    Console.WriteLine(\"v=\" + q.P(21).ToString());\n",
             "    var q := new Q();\n"
             "    var s: IShape := q;\n"
             "    Console.WriteLine(\"i=\" + s.Size().ToString());\n"
             "    Console.WriteLine(\"v=\" + q.P(21).ToString());\n",
             "i=5\nv=42\n");
}

// ROW 6 — THE LEAK ROW: the issue's repro, 201 iterations, under ASan/LSan.
// Each iteration allocates a fresh string and hands it to the `string`
// overload, so a call that reached the wrong slot (and a signature that
// mismatched the callee's) could not hide under the sanitizer's noise.
//
// The printed total is 694: the lengths of "s0".."s200" — 10 x 2 + 90 x 3 +
// 101 x 4 = 20 + 270 + 404.
//
// RED without the fix: the call bound to the importer's `Priv(y: string)` —
// which sits at the importer's slot 7 — and that slot is the EXPORTER's
// `Priv(x: int)`: the string pointer was read as the int parameter, the
// product overflowed, and the program died with `System.OverflowException`
// (exit 70) before it printed anything (MEASURED on the pre-fix tree).
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_private_virtual_loop_201_has_no_leak_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"OverloadLib", lib(kPrivateBefore)});
    mods.push_back({"OverloadApp",
                    "module OverloadApp;\n"
                    "import System;\n"
                    "import OverloadLib;\n"
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    var q := new OverloadLib.Q();\n"
                    "    var total := 0;\n"
                    "    for var i in 0..200 do\n"
                    "      var s := $\"s{i}\";\n"
                    "      total := total + q.Priv(s);\n"
                    "    end for;\n"
                    "    Console.WriteLine(\"total=\" + total.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods),
                                                     "OverloadApp");
    ranWith(r, "total=694\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A HIDDEN virtual whose SIGNATURE NAMES A NON-EXPORTED TYPE.
//
// The importer cannot re-declare such a member: the type it names does not
// resolve there, and lowering it refused the WHOLE import ("cannot lower
// imported Named type `Q.Secret`" — the first review's finding). So it
// crosses as a SLOT PLACEHOLDER: its place in the member list reserves the
// slot, and the importer declares the EXPORTER's implementation of it under
// the exporter's own linkage name (`functionName`, whose signature-key suffix
// the importer renders from the wire's parameter spellings exactly as the
// exporter did) with an opaque function type, so no signature type is
// lowered. §2.8.2 keeps a non-exported member's implementation the
// exporter's, and the exporter's own `this.Hidden(...)` reads that slot of a
// consumer's DERIVED class's vtable — left empty, the call jumped to address
// 0 (the second review's finding).
// ---------------------------------------------------------------------------

// ROW 7 — a private virtual whose parameter names an `internal` NESTED
// class, with a PUBLIC VIRTUAL after it: the placeholder's SLOT must still be
// reserved, so the later virtual keeps the slot the exporter numbered for it
// (§2.8.3 rule 4).
//
// RED without the fix: the consumer's `P(21)` reads the hidden member's slot
// (`v=999`, the twin prints `v=42`).
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_hidden_nested_type_keeps_the_later_virtual_slot_spec_2_8_3) {
    const char body[] =
        "public class Q\n"
        "  internal class Secret\n"
        "  end Secret;\n"
        "  private virtual method Hidden(s: Secret): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public virtual method P(x: int): int\n"
        "    return x * 2;\n"
        "  end P;\n"
        "  public method CallP(): int\n"
        "    return this.P(21);\n"
        "  end CallP;\n"
        "end Q;\n";
    bothWays(body, "",
             "    var q := new OverloadLib.Q();\n"
             "    Console.WriteLine(\"v=\" + q.P(21).ToString());\n",
             "    var q := new Q();\n"
             "    Console.WriteLine(\"v=\" + q.P(21).ToString());\n",
             "v=42\n");
}

// The class of rows 8 and 9: a hidden virtual naming an `internal` nested
// class, called on `this` by the exporter's own public method; the consumer
// derives from it, so the call reads the consumer-built vtable's slot.
const char kDerivedMain[] =
    "    var d := new D();\n"
    "    var q: OverloadLib.Q := d;\n";
const char kDerivedMainTwin[] =
    "    var d := new D();\n"
    "    var q: Q := d;\n";

// ROW 8 — the SECOND REVIEW'S REPRO: a consumer-derived class over an imported
// class whose hidden virtual names a hidden nested type, and the exporter
// calls that virtual on `this`. The derived class's slot must hold the
// EXPORTER's implementation.
//
// RED without the fix: `h=7` (the shifted slot reached the derived class's
// own `Own()`); with the slot placeholder but no implementation in it the
// program died with SIGSEGV (a NULL vtable slot). The twin prints `h=999`.
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_hidden_typed_virtual_slot_holds_the_exporters_body_in_a_derived_vtable_spec_2_8_2) {
    const char body[] =
        "public class Q\n"
        "  internal class Secret\n"
        "  end Secret;\n"
        "  private virtual method Hidden(s: Secret): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public method UseHidden(): int\n"
        "    return this.Hidden(new Secret());\n"
        "  end UseHidden;\n"
        "end Q;\n";
    const char extra[] =
        "public class D: OverloadLib.Q\n"
        "  public virtual method Own(): int\n"
        "    return 7;\n"
        "  end Own;\n"
        "end D;\n";
    const char extraTwin[] =
        "public class D: Q\n"
        "  public virtual method Own(): int\n"
        "    return 7;\n"
        "  end Own;\n"
        "end D;\n";
    std::vector<ModuleSource> mods;
    mods.push_back({"OverloadLib", lib(body)});
    mods.push_back({"OverloadApp",
                    app(extra, std::string(kDerivedMain) +
                                   "    Console.WriteLine(\"h=\" + "
                                   "q.UseHidden().ToString());\n")});
    ranWith(bezel::test::runAotModules(mods, "OverloadApp"), "h=999\n");
    std::vector<ModuleSource> one;
    one.push_back({"OverloadLib",
                   twin(body, extraTwin,
                        std::string(kDerivedMainTwin) +
                            "    Console.WriteLine(\"h=\" + "
                            "q.UseHidden().ToString());\n")});
    ranWith(bezel::test::runAotModules(one, "OverloadLib"), "h=999\n");
}

// ROW 9 — the same, with the hidden virtual OVERLOADED by a public virtual of
// the SAME NAME: the two share `bz$<Class>$Hidden` and differ only by the
// signature-key suffix, so the slot holds the hidden overload's body only if
// the importer renders the hidden parameter's spelling as the exporter did (a
// wrong suffix would bind the PUBLIC overload's symbol, a silent wrong value,
// or name no symbol at all, a link error).
//
// RED without the fix: `h=<garbage> v=42` (the shifted slot); with an empty
// placeholder slot, SIGSEGV. The twin prints `h=999 v=42`.
BEZEL_TEST(imported_virtual_private_slot_10785,
           imported_hidden_typed_overload_slot_binds_its_own_signature_key_spec_2_8_2) {
    const char body[] =
        "public class Q\n"
        "  internal class Secret\n"
        "  end Secret;\n"
        "  private virtual method Hidden(s: Secret): int\n"
        "    return 999;\n"
        "  end Hidden;\n"
        "  public virtual method Hidden(x: int): int\n"
        "    return x * 2;\n"
        "  end Hidden;\n"
        "  public method UseHidden(): int\n"
        "    return this.Hidden(new Secret());\n"
        "  end UseHidden;\n"
        "end Q;\n";
    const char extra[] =
        "public class D: OverloadLib.Q\n"
        "  public virtual method Own(): int\n"
        "    return 7;\n"
        "  end Own;\n"
        "end D;\n";
    const char extraTwin[] =
        "public class D: Q\n"
        "  public virtual method Own(): int\n"
        "    return 7;\n"
        "  end Own;\n"
        "end D;\n";
    const std::string calls =
        "    Console.WriteLine(\"h=\" + q.UseHidden().ToString());\n"
        "    Console.WriteLine(\"v=\" + q.Hidden(21).ToString());\n";
    std::vector<ModuleSource> mods;
    mods.push_back({"OverloadLib", lib(body)});
    mods.push_back({"OverloadApp", app(extra, kDerivedMain + calls)});
    ranWith(bezel::test::runAotModules(mods, "OverloadApp"), "h=999\nv=42\n");
    std::vector<ModuleSource> one;
    one.push_back({"OverloadLib", twin(body, extraTwin, kDerivedMainTwin + calls)});
    ranWith(bezel::test::runAotModules(one, "OverloadLib"), "h=999\nv=42\n");
}
