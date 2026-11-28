// Spec-derived tests for issue #9752 — a residual of #9730's owning-match
// sink rule. A store performed INSIDE a lambda body in the arm of an owning
// match (`case move o of Has(b) => ...`) was never judged: the arm walk did
// not enter lambda bodies, so `var g := lambda() => bs.Add(b); g();` and
// `var g := lambda() => fs.Add(lambda() => b.v); g();` compiled clean and
// stored a borrow of (or a closure over) the payload binding into a
// collection that outlives the arm.
//
// §35.5 *The owning match* (v0.360): an `owned`-payload binding "is an owned
// local of the arm body's scope". §28.3.8 provenance clause 1 and the sink
// rule: a function value capturing it "may not be stored in a field, in any
// collection, ...". §28.11: a borrow of a scope-bound binding may not be
// stored into a collection that outlives that scope. A closure created in the
// arm runs while the arm is live, so a store it performs is the arm's own.
//
// Every rejected program below compiled clean on r30-c1 (80e918e8d) and ran
// with an ASan heap-use-after-free or SEGV (MEASURED). Every row loops 200
// times and asserts the diagnostic text.
//
// per §28.3.8 (v0.360) sink rule, provenance clause 1; §28.11; §35.5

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

// #9752 repro 1: the lambda body stores a borrow of `b` into the outer `bs`.
// Arm body: `var g := lambda() => bs.Add(b); g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, lambda_body_borrow_store) {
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
    "        Has(b) => do var g := lambda() => bs.Add(b); g(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `bs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// #9752 repro 2: the lambda body stores a closure over `b` into the outer `fs`.
// Arm body: `var g := lambda() => fs.Add(lambda() => b.v); g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, lambda_body_closure_store) {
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
    "        Has(b) => do var g := lambda() => fs.Add(lambda() => b.v); g(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// A block-bodied lambda storing through its own alias of the outer collection.
// Arm body: `var g := lambda() => do var h := bs; h.Add(b); end; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, block_lambda_alias_store) {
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
    "        Has(b) => do var g := lambda() => do var h := bs; h.Add(b); end; g(); end,\n"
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

// A block-bodied lambda storing through its own local, reassigned to the outer collection.
// Arm body: `var g := lambda() => do var loc := new Array<Box>(); var t := loc; t := bs; t.Add(b); end; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, block_lambda_reassigned_local_alias_store) {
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
    "        Has(b) => do var g := lambda() => do var loc := new Array<Box>(); var t := loc; t := bs; t.Add(b); end; g(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `t` (an alias of `bs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A block-bodied lambda storing through a call-initialized alias of outer storage.
// Arm body: `var g := lambda() => do var h := holder.Boxes(); h.Add(b); end; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, block_lambda_call_initializer_store) {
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
    "        Has(b) => do var g := lambda() => do var h := holder.Boxes(); h.Add(b); end; g(); end,\n"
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

// The lambda is passed to a method that invokes it.
// Arm body: `Run(lambda() => do bs.Add(b); end);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, lambda_passed_as_argument_store) {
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
    "        Has(b) => do Run(lambda() => do bs.Add(b); end); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `bs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The lambda literal sits inside an `if` branch of the arm.
// Arm body: `if i >= 0 then Run(lambda() => do bs.Add(b); end); end;`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, lambda_in_if_branch_store) {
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
    "        Has(b) => do if i >= 0 then Run(lambda() => do bs.Add(b); end); end; end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `bs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The store sits in a lambda nested in a lambda.
// Arm body: `var g := lambda() => do var g2 := lambda() => bs.Add(b); g2(); end; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, nested_lambda_body_store) {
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
    "        Has(b) => do var g := lambda() => do var g2 := lambda() => bs.Add(b); g2(); end; g(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `bs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The lambda captures an arm-local that is reassigned to the outer collection after the literal and before the call.
// Arm body: `var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Add(b); h := bs; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, captured_alias_reassigned_after_lambda_store) {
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
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Add(b); h := bs; g(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kUnresolvedClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A second lambda reassigns the captured local to the outer collection.
// Arm body: `var loc := new Array<Box>(); var h := loc; var g1 := lambda() => h.Add(b); var g2 := lambda() => do h := bs; end; g2(); g1();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, captured_alias_reassigned_in_other_lambda_store) {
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
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var g1 := lambda() => h.Add(b); var g2 := lambda() => do h := bs; end; g2(); g1(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kUnresolvedClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The store's receiver is the lambda's own parameter, bound to the outer collection by the call.
// Arm body: `var g := lambda(xs: Array<Box>) => xs.Add(b); g(bs);`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, lambda_parameter_receiver_store) {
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
    "        Has(b) => do var g := lambda(xs: Array<Box>) => xs.Add(b); g(bs); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `xs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The lambda body assigns a borrow of `b` to an outer local (the assignment shape of the same rule).
// Arm body: `var g := lambda() => do keep := b; end; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, lambda_body_assignment_to_outer_local) {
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
    "        Has(b) => do var g := lambda() => do keep := b; end; g(); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this assignment stores owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "the assignment target outlives the arm's own block"));
}

// Control: a lambda storing into a collection it creates itself stays local. Base-green; kept as a named twin.
// Arm body: `var g := lambda() => do var t := new Array<Box>(); t.Add(b); total := total + t.Count; end; g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, control_lambda_local_collection_admitted) {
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
    "        Has(b) => do var g := lambda() => do var t := new Array<Box>(); t.Add(b); total := total + t.Count; end; g(); end,\n"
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

// Control: a lambda that only reads `b` while the arm is live is admitted. Base-green; kept as a named twin.
// Arm body: `var g := lambda() => b.v; total := total + g();`
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_lambda_body_store_9752, control_lambda_reads_payload_admitted) {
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
    "        Has(b) => do var g := lambda() => b.v; total := total + g(); end,\n"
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
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}
