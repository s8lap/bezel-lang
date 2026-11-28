// Spec-derived regression tests for issue #9734: two borrow producers #9711
// left unclassified, so `move` of the local bound from them was accepted and
// the stored element was disposed twice (heap-use-after-free under ASan).
//
//  (1) `GetOrAdd`: stdlib §4.9 (v0.360) `OwningDictionary<K,V>.GetOrAdd(key,
//      factory: (K) -> owned V): V;  // returns borrow` and §4.8
//      `Dictionary<K,V>.GetOrAdd(key, factory): V`. The result is a borrow of
//      the now-stored value.
//
// Spec §28.3.7 (v0.360): `var b := owner; var c := move b; // error: b is a
// borrow; there is nothing to transfer`; §28.3.4 *Producers* "Any call"; §28.8.
//
// ORACLE: `runAotChecked`; every row is a compile-time rejection that pins the
// specific diagnostic text.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

constexpr const char* kHead =
    "module M; import System;\n"
    "class Pt\n"
    "  public v: int;\n"
    "  public constructor(v: int) this.v := v; end constructor;\n"
    "end Pt;\n"
    "class F\n"
    "  public static method Mk(k: string): owned Pt return new Pt(8); end Mk;\n"
    "end F;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

std::string program(const std::string& body) {
    return std::string(kHead) + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 1 — stdlib §4.9 `OwningDictionary.GetOrAdd(...): V  // returns borrow`.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_owning_dictionary_getoradd_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    var b := d.GetOrAdd(\"k\", lambda(k: string) => F.Mk(k));\n"
        "    using var y := move b;\n")));
}

// ROW 2 — stdlib §4.8 `Dictionary.GetOrAdd(key, factory): V`.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_dictionary_getoradd_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var p := new Pt(9);\n"
        "    var d := new Dictionary<string, Pt>();\n"
        "    var b := d.GetOrAdd(\"k\", lambda(k: string) => p);\n"
        "    using var y := move b;\n")));
}
