// Issue #9535 — a callee that stored its plain function-typed parameter in a local
// collection leaked the caller's closure (64 B per call).
//
// §40.1, v0.388: such a parameter may not be "stored into any collection, a local one
// included: a function value read from a collection carries the empty set". The leaking
// programs are refused, in each of the issue's four spellings (#5518).

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

const char* const kNeedle =
    "may not be stored into a collection — a function-typed holder admits only a "
    "capture-free value";

const char* kDirectLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    arr.Add(g);\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

const char* kAllBorrowLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    var f := (if true then g else g);\n"
    "    arr.Add(f);\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

const char* kAliasLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [];\n"
    "    var h := g;\n"
    "    arr.Add(h);\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

const char* kLiteralLocalCollectionStore =
    "module M;\n"
    "public class Program\n"
    "  static method Use(g: (int) -> int): int\n"
    "    var arr: Array<(int) -> int> := [g];\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var g := lambda(x: int) => x * 7;\n"
    "      t := t + Program.Use(g);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

BEZEL_TEST(call_bounded_local_collection_store_9535,
           direct_store_of_a_call_bounded_callback_into_a_local_collection_is_refused_spec_40_1) {
    BEZEL_EXPECT_EQ(notRefused({{"store", kDirectLocalCollectionStore}}, kNeedle),
                    std::string{});
}

BEZEL_TEST(call_bounded_local_collection_store_9535,
           all_borrow_store_of_a_call_bounded_callback_into_a_local_collection_is_refused_spec_40_1) {
    BEZEL_EXPECT_EQ(notRefused({{"store", kAllBorrowLocalCollectionStore}}, kNeedle),
                    std::string{});
}

BEZEL_TEST(call_bounded_local_collection_store_9535,
           alias_store_of_a_call_bounded_callback_into_a_local_collection_is_refused_spec_40_1) {
    BEZEL_EXPECT_EQ(notRefused({{"store", kAliasLocalCollectionStore}}, kNeedle),
                    std::string{});
}

BEZEL_TEST(call_bounded_local_collection_store_9535,
           literal_store_of_a_call_bounded_callback_into_a_local_collection_is_refused_spec_40_1) {
    BEZEL_EXPECT_EQ(notRefused({{"store", kLiteralLocalCollectionStore}}, kNeedle),
                    std::string{});
}
