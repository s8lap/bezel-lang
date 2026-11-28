// Spec-derived tests for issue #9767 — a residual of #9749's owning-match
// receiver resolution. #9749 tracks whether an arm-local may alias a
// collection that outlives the arm at every `:=` declaration and assignment
// of it. A write through a `ref` or plain `out` ARGUMENT is also an
// assignment of the local (§22.3), and the walk did not see it: the alias
// kept its arm-local answer, and a store of the payload binding through it
// reached the outer collection.
//
// §35.5 *The owning match* (v0.360): an `owned`-payload binding "is an owned
// local of the arm body's scope". §28.11: a borrow of a scope-bound binding
// may not be stored into a collection that outlives that scope.
// §28.3.8, *A `ref` or plain `out` location outlives the call* (v0.360): "the
// callee may store into it a borrow sourced at its receiver, a plain
// parameter, or static storage", "after the call the location's source set
// is their union", and "The rule reads only the callee's signature: a callee
// that stores nothing is checked as one that stores everything."
//
// Every rejected program below compiled clean on r30-c1 (2bf9cc7c8); the
// three issue shapes and the loop/condition/lambda variants ran with an ASan
// heap-use-after-free (MEASURED, 200 iterations). Every row loops 200 times
// and asserts the diagnostic text.
//
// per §28.3.8 (v0.360); §22.3; §28.11; §35.5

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
static const char* kStoreClause =
    "borrow would outlive its source (§28.11 borrowing-collection store rule)";
static const char* kUnresolvedClause =
    "which may outlive the arm's own block (its value is not provably "
    "arm-local, so it is treated as one that does)";

// #9767 shape (1): a plain `out` argument reassigns the arm-local alias `h`; the callee stores the outer holder's field there.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; _ := holder.TryBoxes(out h); h.Add(b); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, out_arg_reassigns_alias_to_outer_holder) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; _ := holder.TryBoxes(out h); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `holder`), which outlives the arm's own block"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// #9767 shape (2): a `ref` argument reassigns `h` to the call's plain argument `bs`.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; SetTo(ref h, bs); h.Add(b); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, ref_arg_reassigns_alias_to_outer_collection) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; SetTo(ref h, bs); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`), which outlives the arm's own block"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// #9767 shape (3): `h` is captured by a lambda, then written through an `out` argument before the closure runs.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Add(b); _ := holder.TryBoxes(out h); g(); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, out_arg_after_capturing_lambda) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Add(b); _ := holder.TryBoxes(out h); g(); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h`, "));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kUnresolvedClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A `ref` location may receive static storage, so even with every argument arm-local the callee's signature, not its body, decides: "a callee that stores nothing is checked as one that stores everything" (§28.3.8).
// Arm body: `Has(b) => do var loc := new Array<Box>(); var loc2 := new Array<Box>(); var h := loc; SetTo(ref h, loc2); h.Add(b); total := total + loc2.Count; end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, ref_arg_every_argument_arm_local_is_signature_only) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var loc2 := new Array<Box>(); var h := loc; SetTo(ref h, loc2); h.Add(b); total := total + loc2.Count; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h`, "));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kUnresolvedClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A `ref` callee whose body only reads the location (`Peek`) is still checked as one that stores everything (§28.3.8).
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; total := total + Peek(ref h); h.Add(b); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, read_only_ref_callee_is_checked_as_storing) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; total := total + Peek(ref h); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h`, "));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kUnresolvedClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A `ref` argument in an expression-bodied lambda reassigns the captured `h`; the closure runs before the store.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => SetTo(ref h, bs); g(); h.Add(b); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, ref_arg_in_expression_lambda_body) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => SetTo(ref h, bs); g(); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`), which outlives the arm's own block"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The same through a block-bodied lambda.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => do SetTo(ref h, bs); end; g(); h.Add(b); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, ref_arg_in_block_lambda_body) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => do SetTo(ref h, bs); end; g(); h.Add(b); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`), which outlives the arm's own block"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// Loop-carried: the store on the second iteration goes through the alias the first iteration's `ref` call left.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; var j := 0; while j < 2 do h.Add(b); SetTo(ref h, bs); j := j + 1; end; end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, ref_arg_loop_carried) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var j := 0; while j < 2 do h.Add(b); SetTo(ref h, bs); j := j + 1; end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`), which outlives the arm's own block"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A `ref` argument in an `if` condition reassigns `h` before the guarded store.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; if TrySet(ref h, bs) then h.Add(b); end; end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, ref_arg_in_if_condition) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; if TrySet(ref h, bs) then h.Add(b); end; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h` (an alias of `bs`), which outlives the arm's own block"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// A closure that stores into the captured `h`, run after a `ref` call reassigned it.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Add(b); SetTo(ref h, bs); g(); end,`
// per §28.3.8 (v0.360) *A `ref` or plain `out` location outlives the call*, §22.3, §28.11, §35.5
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, capturing_lambda_store_then_ref_arg) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var g := lambda() => h.Add(b); SetTo(ref h, bs); g(); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `h`, "));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kUnresolvedClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// Control: after the `ref` call `h` is reassigned to the arm-local `loc`, so the store lands in an arm-local collection (§28.11 admits it). Base-green.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; SetTo(ref h, bs); h := loc; h.Add(b); total := total + loc.Count; end,`
// per §28.11, §28.3.8 (v0.360)
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, control_ref_arg_then_reassigned_arm_local_admitted) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; SetTo(ref h, bs); h := loc; h.Add(b); total := total + loc.Count; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// Control: a `ref` argument of a non-borrow-carrying type (`int`) leaves the collection alias arm-local. Base-green.
// Arm body: `Has(b) => do var loc := new Array<Box>(); var h := loc; var n := 0; Bump(ref n); h.Add(b); total := total + n + loc.Count; end,`
// per §28.11, §28.3.8 (v0.360)
BEZEL_TEST(owning_match_arm_ref_out_arg_alias_store_9767, control_int_ref_arg_admitted) {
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
    "  private owned boxes: Array<Box>;\n"
    "  public constructor()\n"
    "    boxes := new Array<Box>();\n"
    "  end constructor;\n"
    "  public method TryBoxes(out r: Array<Box>): bool\n"
    "    r := boxes;\n"
    "    return true;\n"
    "  end TryBoxes;\n"
    "  public method Count(): int\n"
    "    var t := 0;\n"
    "    for var w in boxes do t := t + w.v; end;\n"
    "    return t;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method SetTo(ref r: Array<Box>, x: Array<Box>)\n"
    "    r := x;\n"
    "  end SetTo;\n"
    "  public static method TrySet(ref r: Array<Box>, x: Array<Box>): bool\n"
    "    r := x;\n"
    "    return true;\n"
    "  end TrySet;\n"
    "  public static method Peek(ref r: Array<Box>): int\n"
    "    return r.Count;\n"
    "  end Peek;\n"
    "  public static method Bump(ref n: int)\n"
    "    n := n + 1;\n"
    "  end Bump;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var bs := new Array<Box>();\n"
    "    var od := new Dictionary<int, Box>();\n"
    "    var holder := new Holder();\n"
    "    var keep: Box? := null;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var loc := new Array<Box>(); var h := loc; var n := 0; Bump(ref n); h.Add(b); total := total + n + loc.Count; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var w in bs do total := total + w.v; end;\n"
    "    for var k in od.Keys do total := total + od[k].v; end;\n"
    "    total := total + holder.Count();\n"
    "    if keep <> null then total := total + keep!.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n"));
}
