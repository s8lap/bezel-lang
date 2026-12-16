// Codegen / runtime — issue #10127 (§28.9 / §28.11, stdlib §5, v0.361):
// `ToDictionary` with a `string` key selector did not balance the key
// selector's +1 result, and the one-selector form did not balance the value
// slot.
//
// THE DEFECT (runtime `bz_lazy_to_dict`, the `key_is_string` arm). The key
// closure returns its `string` at +1 (the closure-call convention: a lambda
// body normalizes its string return to +1). The string-mode table copies the
// key BYTES (`bz_dict_set_str` stores `bz_key_dup(k, k_len, k_w)`), so the
// table holds no reference to the key object — the key slot keeps the key's
// bytes, not the key (§28.11's element-slot policy; the same shape the `Add`
// / indexer-set path has always had) — and nobody gave the closure's +1
// back. In the one-selector form the VALUE slot holds the receiver's element
// with no reference of its own, while the dictionary's disposal releases
// every string value, so a fresh key aborted with "refcount over-release
// (string)" and the identity key balanced only by accident (the key's leaked
// +1 cancelled the dictionary's release of the borrowed element).
//
// THE FIX (runtime `src/runtime/bezel_runtime_collections.cpp`, codegen
// `src/codegen/LlvmBackend_Calls3.cpp`).
//   * the KEY: the runtime releases the key selector's +1 right after the
//     store, and on the duplicate-key throw path (where the key is not
//     stored either) — the same rule GroupBy's string-keyed path follows for
//     a key it does not keep;
//   * the VALUE: the one-selector form's value column takes a reference of
//     its own (the §28.11 shared-reference row: the collection holds a
//     reference of ITS OWN on the element it stores, and gives that reference
//     back when the slot goes away — the same +1 every other
//     `Dictionary<string, string>` insert takes), and the runtime's
//     paired-value flag gives it back on EVERY disposal path — the `using var`
//     free (which passes the string-release disposer) AND the plain-`var` free
//     (which passes none, so the value reference would otherwise never come
//     back);
//   * the SELECTOR closures are statement-bounded temporaries, so a captured
//     `string` local's release belongs to the local's owner scope (the
//     `inArgumentLambda_` signal of #3778 / #8834) — otherwise the closure's
//     destructor would spend the captured local's reference at the end of the
//     statement, and the runtime's key give-back would leave the local's
//     string with no holder at all (a heap-use-after-free on the next read).
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (r30-c1) and
// GREEN with the fix:
//   * the two-selector form leaks every key (LSan fires on the base);
//   * the one-selector form with a FRESH key aborts on the base with
//     "refcount over-release (string)";
//   * the plain-`var` form leaks the value reference on the base (the
//     disposal passes no per-value disposer);
//   * the duplicate-key throw path leaks the key references on the base;
//   * the captured-key shape leaks the key on the base and would be a
//     heap-use-after-free ("freed by bz$lam$0$envdtor") under a fix that
//     gives the key back without the owner-scope signal;
//   * the `Select`-sourced spelling leaks every key on the base.
//
// The base-green boundaries (the one-selector IDENTITY key, which balances on
// the base only by accident, the int-key control, the empty source and the
// read-then-dispose shape) are NOT gtest rows: they are green on the base, so
// they live with the lane's probe corpus under
// `<scratch>/probes/corpus-candidates/` instead.
//
// The VALUE oracle is the program's stdout (JitResult::stdoutText), not the
// exit code: a program's exit status is 8-bit (0..255), and the counters
// below are in the hundreds or thousands.
//
// Spec: §28.9 (a runtime-managed value is reclaimed by the implementation
// exactly once), §28.11's *element slot policy* (a `string` value is the
// *runtime-managed reference* row — the borrowing family's "shared references"
// slot: the collection holds a reference of its OWN on the element it stores
// and gives it back when the slot goes away; a dictionary's key slot keeps the
// key's BYTES, not the key — the same shape the `Add` / indexer-set path has
// always had), stdlib §4.8 / §5 (`ToDictionary`'s materialization and its
// value-copy members).

#include <cstdlib>
#include <string>

#include "support/aot_support.hpp"        // runAotChecked — AOT + ASan/LSan
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Save/restore BEZEL_AOT_DETECT_LEAKS around a row: the leak oracle has to be
// ARMED for the row, and the gate may run a whole shard with the knob set, so
// a row that asserts knob-OFF behaviour must not be polluted. Same shape as
// tests/codegen/todictionary_duplicate_key_leak_5421_test.cpp.
class LeakEnv {
public:
    explicit LeakEnv(const char* value) {
        const char* prev = std::getenv("BEZEL_AOT_DETECT_LEAKS");
        had_ = prev != nullptr;
        if (had_) prev_ = prev;
        if (value) ::setenv("BEZEL_AOT_DETECT_LEAKS", value, /*overwrite=*/1);
        else       ::unsetenv("BEZEL_AOT_DETECT_LEAKS");
    }
    ~LeakEnv() {
        if (had_) ::setenv("BEZEL_AOT_DETECT_LEAKS", prev_.c_str(), 1);
        else      ::unsetenv("BEZEL_AOT_DETECT_LEAKS");
    }
    LeakEnv(const LeakEnv&) = delete;
    LeakEnv& operator=(const LeakEnv&) = delete;
private:
    bool had_ = false;
    std::string prev_;
};

// The harness SKIPS (loudly, counted) when clang is absent; a row that asserts
// through that would be asserting on an unarmed oracle. A toolchain skip and a
// real finding are DIFFERENT outcomes (the #3733 silent-skip defect).
bool skipped(const JitResult& r) {
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("SKIP") == std::string::npos) continue;
        if (d.message.find("sanitizer fired") != std::string::npos) return false;
        return true;
    }
    return false;
}

// A program that prints its counter and returns 0 on the normal path.
std::string prog(const std::string& mainBody) {
    return "module M; class C public static method Main(): int " + mainBody +
           " end Main; end C;";
}

// The issue's own repro shape: the TWO-selector form over a `string` source.
// The key selector is the identity (`lambda(s) => s`), so the key IS the
// element; the table copies the key's bytes and must give the closure's +1
// back. On the base every key leaked (3 keys x 200 passes = 600).
//
// The source array is declared INSIDE the loop and its elements are MINTED
// (`"a" + i.ToString()`), not literals: a leak of a reference to a literal is
// invisible to LeakSanitizer (the literal's allocation stays reachable from
// the static table), and an array declared outside the loop keeps its
// elements reachable until the program exits — so a leak of a reference to
// those elements is invisible too. Both would make this row VACUOUS on the
// base (it must be RED there).
const char* kTwoSelectorStringKey =
    "var t := 0; "
    "for var i in 0 ..< 200 do "
    "  using var a: Array<string> := "
    "      [\"a\" + i.ToString(), \"bb\" + i.ToString(), \"c\" + i.ToString()]; "
    "  using var d := a.ToDictionary(lambda(s) => s, lambda(s) => s.Length); "
    "  t := t + d.Count; "
    "end for; "
    "Console.WriteLine(t); "
    "return 0; ";

// The one-selector form with a FRESH key. The value slot holds the element,
// so the table must take a reference of its own for the value; on the base it
// took none and the dictionary's disposal released the element it never took
// — "bezel: fatal: refcount over-release (string)".
const char* kOneSelectorFreshKey =
    "var t := 0; "
    "for var i in 0 ..< 200 do "
    "  using var a: Array<string> := [\"a\" + i.ToString(), \"bb\" + i.ToString()]; "
    "  using var d := a.ToDictionary(lambda(s) => s + \"!\"); "
    "  t := t + d.Count; "
    "end for; "
    "Console.WriteLine(t); "
    "return 0; ";

// The PLAIN-`var` spelling of the same shape. Its disposal is
// `bz_dict_free(d, null)` — no per-value disposer — so a value reference the
// table took must be given back by the table itself (the runtime's paired
// value column). On the base the table took none, so the element was released
// by the source array alone; what the base leaks here is the KEY selector's
// +1 on that element (the closure's own reference to it), which the source
// array's release does not discharge.
const char* kPlainVarOneSelector =
    "var t := 0; "
    "for var i in 0 ..< 200 do "
    "  using var a: Array<string> := [\"a\" + i.ToString(), \"bb\" + i.ToString()]; "
    "  var d := a.ToDictionary(lambda(s) => s); "
    "  t := t + d.Count; "
    "end for; "
    "Console.WriteLine(t); "
    "return 0; ";

// The duplicate-key throw path: the key that is NOT stored must have its +1
// given back too, and the partially-built table's values must come back with
// it. On the base the keys leaked once per pass.
const char* kDuplicateKeyThrowPath =
    "var t := 0; "
    "for var i in 0 ..< 200 do "
    "  using var a: Array<string> := "
    "      [\"x\" + i.ToString(), \"y\" + i.ToString(), \"x\" + i.ToString()]; "
    "  try "
    "    var d := a.ToDictionary(lambda(s) => s + \"!\"); "
    "    t := t + d.Count; "
    "  catch "
    "    var e: ArgumentException => t := t + 1; "
    "  end; "
    "end for; "
    "Console.WriteLine(t); "
    "return 0; ";

// The CAPTURED key: the key selector returns a captured local, and the local
// is read AFTER the statement. The selector closure is a statement-bounded
// temporary, so the captured string's release belongs to the local's owner
// scope. On the base the key leaked; under a fix that gives the key back
// without that owner-scope signal the captured string would have no holder
// when the closure's destructor ran — a heap-use-after-free ("freed by
// bz$lam$0$envdtor") on the read below.
//
// The expected total: d.Count (1) per pass = 200, plus cap.Length per pass
// where cap = "cap" + i.ToString(): 4 for i in 0..9, 5 for i in 10..99, 6 for
// i in 100..199 → 10*4 + 90*5 + 100*6 = 1090. Total 1290.
const char* kCapturedStringKey =
    "var t := 0; "
    "for var i in 0 ..< 200 do "
    "  var cap := \"cap\" + i.ToString(); "
    "  using var a: Array<string> := [\"a\" + i.ToString()]; "
    "  using var d := a.ToDictionary(lambda(s) => cap, lambda(s) => s.Length); "
    "  t := t + d.Count; "
    "  t := t + cap.Length; "
    "end for; "
    "Console.WriteLine(t); "
    "return 0; ";

// The `Select`-sourced spelling from the issue's own context note: the
// pipeline's element is minted by the projection, and the ToDictionary's key
// selector is the identity over it. On the base every key leaked.
const char* kSelectSourcedStringKey =
    "var t := 0; "
    "for var i in 0 ..< 200 do "
    "  using var a: Array<string> := [\"a\" + i.ToString(), \"bb\" + i.ToString()]; "
    "  using var d := a.Select(lambda(s) => \"k\" + s) "
    "                     .ToDictionary(lambda(s) => s, lambda(s) => s.Length); "
    "  t := t + d.Count; "
    "end for; "
    "Console.WriteLine(t); "
    "return 0; ";

}  // namespace

// =====================================================================
// #10127 — the two-selector form gives the key selector's +1 back.
// RED on the base: LSan fires (every key leaked). GREEN with the fix.
// =====================================================================
BEZEL_TEST(todictionary_key_value_balance_10127,
           two_selector_string_key_releases_key_result) {
    LeakEnv scope("strict");
    JitResult r = runAotChecked(prog(kTwoSelectorStringKey));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (skipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 3 keys x 200 passes.
    BEZEL_EXPECT_EQ(r.stdoutText, "600\n");
}

// =====================================================================
// #10127 — the one-selector form's VALUE slot owns a reference of its own.
// RED on the base: "refcount over-release (string)" aborts the program.
// =====================================================================
BEZEL_TEST(todictionary_key_value_balance_10127,
           one_selector_fresh_key_value_slot_is_paired) {
    LeakEnv scope("strict");
    JitResult r = runAotChecked(prog(kOneSelectorFreshKey));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (skipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 2 elements x 200 passes.
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// =====================================================================
// #10127 — the PLAIN-`var` disposal path gives the value reference back
// too (its free passes no per-value disposer).
// RED on the base: the element leaked once per pass (LSan fires).
// =====================================================================
BEZEL_TEST(todictionary_key_value_balance_10127,
           plain_var_one_selector_string_value_no_leak) {
    LeakEnv scope("strict");
    JitResult r = runAotChecked(prog(kPlainVarOneSelector));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (skipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 2 elements x 200 passes.
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// =====================================================================
// #10127 — the duplicate-key throw path gives the key reference back (the
// key is not stored either) and the partial table's values with it.
// RED on the base: the keys leaked once per pass.
// =====================================================================
BEZEL_TEST(todictionary_key_value_balance_10127,
           duplicate_key_throw_path_releases_key_result) {
    LeakEnv scope("strict");
    JitResult r = runAotChecked(prog(kDuplicateKeyThrowPath));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (skipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // One ArgumentException per pass.
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// =====================================================================
// #10127 — a CAPTURED key: the closure is a statement-bounded temporary, so
// the captured local keeps its own reference (the owner-scope signal) and the
// later read is not a use-after-free.
// RED on the base (the key leaked); also RED under a fix that gives the key
// back without the owner-scope signal (heap-use-after-free).
// =====================================================================
BEZEL_TEST(todictionary_key_value_balance_10127,
           captured_string_key_keeps_its_reference) {
    LeakEnv scope("strict");
    JitResult r = runAotChecked(prog(kCapturedStringKey));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (skipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // d.Count (200) + cap.Length (10*4 + 90*5 + 100*6 = 1090).
    BEZEL_EXPECT_EQ(r.stdoutText, "1290\n");
}

// =====================================================================
// #10127 — the `Select`-sourced spelling gives every key back too.
// RED on the base: every key leaked.
// =====================================================================
BEZEL_TEST(todictionary_key_value_balance_10127,
           select_sourced_string_key_releases_key_result) {
    LeakEnv scope("strict");
    JitResult r = runAotChecked(prog(kSelectSourcedStringKey));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (skipped(r)) return;
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 2 elements x 200 passes.
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}
