// Spec-derived tests for issue #9730 — two residuals of #9723's owning-match
// sink rule. A closure capturing the transferred payload binding of an owning
// match (`case move o of Has(b) => ...`), or a borrow of it, still reached a
// collection that outlives the arm by a spelling #9723's store shape did not
// see: (1) a store call that is not the whole expression statement
// (`var ok := d.TryAdd(k, lambda() => b.v);`, an `if` / `while` condition, an
// argument of another call, an assignment value); (2) a receiver that is an
// arm-local ALIAS of an outer collection (`var h := fs; h.Add(...)`).
//
// §35.5 *The owning match* (v0.360): an `owned`-payload binding "is an owned
// local of the arm body's scope". §28.3.8 provenance clause 1: a lambda
// literal contributes "a captured owned local its enclosing scope", and the
// sink rule: "While its source set is non-empty, a function value may not be
// stored in a field, in any collection, ...". §28.11: a borrow of a
// scope-bound binding may not be stored into a collection that outlives that
// scope. The plain `fs.Add(lambda() => b.v);` statement is rejected since
// #9723; every program below is the same escape by another spelling and
// compiled clean on r30-c1 with an ASan SEGV / heap-use-after-free.
//
// Every row loops 200 times (a one-shot arm can hide under the sanitizer's
// noise) and asserts the diagnostic text, not just `!r.ran`.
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

// #9730 residual 1: the store call is the initializer of a local (`var ok := d.TryAdd(i, lambda() => b.v);`), not the whole statement. MEASURED on r30-c1: accepted, ASan SEGV in `lam$0`.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, nested_tryadd_in_initializer) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var d := new Dictionary<int, () -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var ok := d.TryAdd(i, lambda() => b.v); if ok then total := total + 0; end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in d.Keys do total := total + d[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.TryAdd(...)` stores a closure that captures owning-match payload binding `b` into `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The store call is an `if` condition. Same escape.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, store_in_if_condition) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var d := new Dictionary<int, () -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do if d.TryAdd(i, lambda() => b.v) then total := total + 0; end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in d.Keys do total := total + d[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.TryAdd(...)` stores a closure that captures owning-match payload binding `b` into `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The store call is a `while` condition operand. Same escape.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, store_in_while_condition) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var d := new Dictionary<int, () -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var go := true; while go and d.TryAdd(i, lambda() => b.v) do go := false; end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in d.Keys do total := total + d[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.TryAdd(...)` stores a closure that captures owning-match payload binding `b` into `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The store call is an argument of another call. Same escape.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, store_nested_in_call_argument) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var d := new Dictionary<int, () -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => Console.WriteLine(d.TryAdd(i, lambda() => b.v)),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in d.Keys do total := total + d[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.TryAdd(...)` stores a closure that captures owning-match payload binding `b` into `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The store call is the value of an assignment to an outer local. Same escape.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, store_in_assignment_value) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var d := new Dictionary<int, () -> int>();\n"
    "    var ok := false;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => ok := d.TryAdd(i, lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in d.Keys do total := total + d[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.TryAdd(...)` stores a closure that captures owning-match payload binding `b` into `d`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// #9730 residual 2: the receiver is an arm-local alias of an outer collection (`var h := fs; h.Add(lambda() => b.v);`). MEASURED on r30-c1: accepted, ASan SEGV in `lam$0`.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, alias_of_outer_collection) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var fs := new Array<() -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := fs; h.Add(lambda() => b.v); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `h` (an alias of `fs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// A chain of `const` aliases of the outer collection. Same escape.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, alias_chain_const_of_outer_collection) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var fs := new Array<() -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do const h := fs; const h2 := h; h2.Add(lambda() => b.v); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "into `h2` (an alias of `fs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The borrow route through an alias: `var h := fs; h.Add(b);` with `fs: Array<Box>` (§28.11 store rule).
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, alias_borrow_store_of_outer_collection) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var fs := new Array<Box>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := fs; h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `fs`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// Both residuals together: a nested store call whose receiver is an alias of an outer dictionary.
// per §28.3.8 (v0.360) sink rule, §28.11, §35.5
BEZEL_TEST(owning_match_arm_nested_alias_store_9730, alias_nested_tryadd_of_outer_dictionary) {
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
    "public class Program\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    var d := new Dictionary<int, () -> int>();\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var h := d; var ok := h.TryAdd(i, lambda() => b.v); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in d.Keys do total := total + d[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "into `h` (an alias of `d`)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}
