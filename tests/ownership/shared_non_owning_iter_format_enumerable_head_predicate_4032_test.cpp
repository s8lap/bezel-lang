// Issue #4032: a borrowed parameter returned as `owned` is refused at every iterable and
// enumerator interface, by a method and by a lambda alike (§36.6 clause 6, §38.2).
//
// The four `IEnumerable` / `IAsyncEnumerable` rows used to assert the opposite: a shared
// predicate exempted those two interfaces, because neither extends `IDisposable`. The
// caller disposes the frame it is handed all the same, so the exempted program freed the
// source twice. Issue #7720 removed the predicate and turned the rows round.

#include <string>

#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::hasErrorMessage;
using bezel::test::parseAndCheckOwnership;

namespace {

constexpr const char* kOwnedReturnDirectBorrow =
    "a borrow cannot be returned as an `owned` value";

// A module prefix that declares a disposable class.
const char* kMod =
    "module M; "
    "class Cell "
    "  public constructor() end constructor; "
    "  destructor end destructor; "
    "end Cell; ";

}  // namespace

// A method.
BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           method_level_ienumerable_rejected_spec_36_6) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class P "
        "  public static method Id(a: IEnumerable<Cell>): "
        "      owned IEnumerable<Cell> => a; "
        "end P;");
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           method_level_iasync_enumerable_rejected_spec_36_6) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class P "
        "  public static method Id(a: IAsyncEnumerable<Cell>): "
        "      owned IAsyncEnumerable<Cell> => a; "
        "end P;");
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           method_level_ienumerator_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class P "
        "  public static method Id(a: IEnumerator<Cell>): "
        "      owned IEnumerator<Cell> => a; "
        "end P;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           method_level_iasync_enumerator_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class P "
        "  public static method Id(a: IAsyncEnumerator<Cell>): "
        "      owned IAsyncEnumerator<Cell> => a; "
        "end P;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           method_level_iowning_enumerable_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class P "
        "  public static method Id(a: IOwningEnumerable<Cell>): "
        "      owned IOwningEnumerable<Cell> => a; "
        "end P;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           method_level_iowning_async_enumerable_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class P "
        "  public static method Id(a: IOwningAsyncEnumerable<Cell>): "
        "      owned IOwningAsyncEnumerable<Cell> => a; "
        "end P;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

// A lambda.
BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           lambda_level_ienumerable_rejected_spec_36_6) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class C "
        "  public static method Main(): int "
        "    var mk: (IEnumerable<Cell>) -> owned IEnumerable<Cell> := "
        "      lambda(a: IEnumerable<Cell>) => a; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           lambda_level_iasync_enumerable_rejected_spec_36_6) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class C "
        "  public static method Main(): int "
        "    var mk: (IAsyncEnumerable<Cell>) -> "
        "          owned IAsyncEnumerable<Cell> := "
        "      lambda(a: IAsyncEnumerable<Cell>) => a; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kOwnedReturnDirectBorrow));
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           lambda_level_ienumerator_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class C "
        "  public static method Main(): int "
        "    var mk: (IEnumerator<Cell>) -> owned IEnumerator<Cell> := "
        "      lambda(a: IEnumerator<Cell>) => a; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           lambda_level_iasync_enumerator_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class C "
        "  public static method Main(): int "
        "    var mk: (IAsyncEnumerator<Cell>) -> "
        "          owned IAsyncEnumerator<Cell> := "
        "      lambda(a: IAsyncEnumerator<Cell>) => a; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           lambda_level_iowning_enumerable_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class C "
        "  public static method Main(): int "
        "    var mk: (IOwningEnumerable<Cell>) -> "
        "          owned IOwningEnumerable<Cell> := "
        "      lambda(a: IOwningEnumerable<Cell>) => a; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
}

BEZEL_TEST(shared_non_owning_iter_format_enumerable_head_predicate_4032,
           lambda_level_iowning_async_enumerable_rejected_spec_28_3) {
    auto r = parseAndCheckOwnership(std::string(kMod) +
        "class C "
        "  public static method Main(): int "
        "    var mk: (IOwningAsyncEnumerable<Cell>) -> "
        "          owned IOwningAsyncEnumerable<Cell> := "
        "      lambda(a: IOwningAsyncEnumerable<Cell>) => a; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
}
