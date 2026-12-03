// #10181 — §9.7's no-temporary-source bullet at a GENERIC record's
// construction site (v0.361).
//
// §9.7 classifies a record field "by the type its declaration gives it, after
// substitution at the instantiation" (§3.6 rule 2). `record R<T>(v: T)`
// instantiated as `R<Array<int>>` therefore has a borrow-carrying field `v`,
// and `new R<Array<int>>([500, 7])` binds a temporary to it exactly like the
// non-generic twin `record R(v: Array<int>)`, which is refused. Scope: the
// construction site outside a generic body (#5649 tracks the body).
//
// per §9.7, §3.6 rule 2, v0.361

#include <string>

#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::OwnershipResult;
using bezel::test::parseAndCheckOwnership;

static const bezel::Diagnostic* findTemp(const OwnershipResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("a borrow-bearing record may not be constructed "
                           "from a temporary bound to its borrow-carrying "
                           "field `v`") != std::string::npos)
            return &d;
    return nullptr;
}

static std::string prog(const std::string& decl, const std::string& ctor) {
    return "module M;\n" + decl +
           "\npublic class C\n  public static method Main()\n    var r := " +
           ctor + ";\n    _ := r;\n  end Main;\nend C;\n";
}

// The generic repro is refused with the non-generic twin's diagnostic, at
// the same construction location.
BEZEL_TEST(ownership_generic_record_from_temporary,
           generic_record_array_arg_refused_10181) {
    auto g = parseAndCheckOwnership(
        prog("public record R<T>(v: T);", "new R<Array<int>>([500, 7])"));
    auto n = parseAndCheckOwnership(
        prog("public record R(v: Array<int>);", "new R([500, 7])"));
    const auto* gd = findTemp(g);
    const auto* nd = findTemp(n);
    BEZEL_EXPECT_TRUE(nd != nullptr);
    BEZEL_EXPECT_TRUE(gd != nullptr);
    if (gd && nd) {
        BEZEL_EXPECT_TRUE(gd->message == nd->message);
        BEZEL_EXPECT_TRUE(gd->location.line == nd->location.line);
    }
}

// Two parameters: only V is substituted to a reference type.
BEZEL_TEST(ownership_generic_record_from_temporary,
           two_param_record_only_v_borrow_carrying_10181) {
    auto r = parseAndCheckOwnership(
        prog("public record R<K, V>(k: K, v: V);",
             "new R<int, Array<int>>(1, [500, 7])"));
    BEZEL_EXPECT_TRUE(findTemp(r) != nullptr);
}
