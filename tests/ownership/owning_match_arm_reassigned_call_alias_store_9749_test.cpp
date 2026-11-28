// Spec-derived tests for issue #9749 — a residual of #9730's owning-match
// sink rule. The receiver of a store in the arm of an owning match
// (`case move o of Has(b) => ...`) was resolved to an outer collection only
// through a SINGLE-ASSIGNMENT arm-local alias with a plain-name initializer.
// A store through an alias that is REASSIGNED in the arm (`var h := loc;
// h := fs; h.Add(lambda() => b.v)`), through one whose initializer is a CALL
// returning a borrow of outer storage (`var h := holder.Items();`,
// `dd.GetOrNull(0)!`), or through a loop variable over an outer
// `Array<Array<T>>`, escaped the rule.
//
// §35.5 *The owning match* (v0.360): an `owned`-payload binding "is an owned
// local of the arm body's scope". §28.3.8 provenance clause 1 and the sink
// rule: a function value capturing it "may not be stored in a field, in any
// collection, ...". §28.11: a borrow of a scope-bound binding may not be
// stored into a collection that outlives that scope. §28.3.5 (row 1 / row 4):
// a call's result is Owned only when its declared return is `owned`; an
// unmarked class return is a Borrow whose source is the receiver — so the
// classification follows the callee's declaration, not its name.
//
// Every rejected program below compiled clean on r30-c1 (80e918e8d) and ran
// with an ASan heap-use-after-free or SEGV (MEASURED). Every row loops 200
// times and asserts the diagnostic text.
//
// per §28.3.8 (v0.360) sink rule, provenance clause 1; §28.3.5; §28.11; §35.5

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

static const char* kOwnedLocalClause =
    "is an owned local of the arm body's scope, disposed at the arm's end "
    "(§35.5, K8.3)";
static const char* kSinkClause =
    "may not be stored in any collection (§28.3.8 provenance clause 1 and "
    "sink rule)";
static const char* kStoreClause =
    "borrow would outlive its source (§28.11 borrowing-collection store rule)";
[[maybe_unused]] static const char* kUnresolvedClause =
    "which may outlive the arm's own block (its value is not provably "
    "arm-local, so it is treated as one that does)";

// #9749 repro 1: an arm-local alias reassigned to the outer `fs` before the store.
// Arm body: `var loc := new Array<() -> int>(); var h := loc; h := fs; h.Add(lambda() => b.v);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, reassigned_alias_closure_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<() -> int>(); var h := loc; h := fs; h.Add(lambda() => b.v); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `h` (an alias of `fs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The borrow route through a reassigned alias (§28.11 store rule).
// Arm body: `var loc := new Array<Box>(); var h := loc; h := bs; h.Add(b);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, reassigned_alias_borrow_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; h := bs; h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The reassignment happens on one branch only; the merge keeps the may-alias-outer answer.
// Arm body: `var loc := new Array<Box>(); var h := loc; if i > 100 then h := bs; end; h.Add(b);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, conditionally_reassigned_alias_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; if i > 100 then h := bs; end; h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The reassignment reaches the store on the next loop iteration.
// Arm body: `var loc := new Array<Box>(); var h := loc; var k := 0; while k < 2 do h.Add(b); h := bs; k := k + 1; end;`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, loop_carried_reassignment_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var k := 0; while k < 2 do h.Add(b); h := bs; k := k + 1; end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A second alias taken from the reassigned one.
// Arm body: `var loc := new Array<Box>(); var h := loc; h := bs; var h2 := h; h2.Add(b);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, alias_of_reassigned_alias_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; h := bs; var h2 := h; h2.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h2` (an alias of `bs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// #9749 repro 2: the initializer is a call whose unmarked return borrows the receiver's storage (§28.3.5 row 4).
// Arm body: `var h := holder.Items(); h.Add(lambda() => b.v);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, call_initializer_borrow_accessor_closure_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := holder.Items(); h.Add(lambda() => b.v); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `h` (an alias of `holder`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The borrow route through a call-initialized alias.
// Arm body: `var h := holder.Boxes(); h.Add(b);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, call_initializer_borrow_accessor_borrow_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := holder.Boxes(); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `holder`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The call's receiver is itself an arm-local alias of the outer object.
// Arm body: `var hh := holder; var h := hh.Boxes(); h.Add(b);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, call_initializer_through_alias_receiver) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var hh := holder; var h := hh.Boxes(); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `holder`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A builtin lookup result (`GetOrNull(k)!`) borrows the dictionary's element.
// Arm body: `var h := dd.GetOrNull(0)!; h.Add(b);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, builtin_lookup_initializer_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := dd.GetOrNull(0)!; h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `dd`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A `for` loop variable over an outer `Array<Array<Box>>` is an element of it.
// Arm body: `for var h in outer do h.Add(b); end;`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, loop_variable_over_outer_nested_array_store) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do for var h in outer do h.Add(b); end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `outer`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// Control: `ToArray()` is a fresh owned copy (stdlib), so the store stays arm-local. Base-green; kept as a named twin of the call-classification row.
// Arm body: `var h := bs.ToArray(); h.Add(b); total := total + h.Count;`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, control_owned_materializer_initializer_admitted) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := bs.ToArray(); h.Add(b); total := total + h.Count; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// Control: a local `new Array` dies with the arm, so the store is admitted. Base-green; kept as a named twin.
// Arm body: `var h := new Array<Box>(); h.Add(b); total := total + h.Count;`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_reassigned_call_alias_store_9749, control_new_array_initializer_admitted) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private owned items: Array<() -> int>;\n"
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    items := new Array<() -> int>();\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method Items(): Array<() -> int> => items;\n"
    "  public method Boxes(): Array<Box> => boxes;\n"
    "  public method Fresh(): owned Array<Box> => new Array<Box>();\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var f in items do t := t + f(); end;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(f: () -> ()) => f();\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var inner := new Array<Box>();\n"
    "    var outer := new Array<Array<Box>>();\n"
    "    outer.Add(inner);\n"
    "    var inner2 := new Array<Box>();\n"
    "    var dd := new Dictionary<int, Array<Box>>();\n"
    "    dd.Add(0, inner2);\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := new Array<Box>(); h.Add(b); total := total + h.Count; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var a in outer do for var w in a do total := total + w.v; end; end;\n"
    "    for var w in dd[0] do total := total + w.v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}
