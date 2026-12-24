// #11266 (§12.5, v0.376): a class that inherits an `abstract` property or indexer
// with an accessor that it cannot override, "because it cannot see the accessor or
// because the nearest overriding declaration leaves it out", must itself be
// `abstract`. Accepted, the base class's own store through the member calls an empty
// vtable slot.

#include "support/sema_support.hpp"
#include "test_harness.hpp"

#include "sema/ExprTypecheck.hpp"
#include "sema/TypeResolution.hpp"

namespace {

bezel::test::SemaResult parseSemaAll(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}

bool hasError(const bezel::test::SemaResult& r, std::string_view text) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(text) != std::string::npos) return true;
    return false;
}

bool hasUnoverridableAccessorError(const bezel::test::SemaResult& r) {
    return hasError(r, "accessor it cannot override");
}

}  // namespace

BEZEL_TEST(sema_abstract_accessor_not_overridable_11266,
           concrete_class_inheriting_an_unoverridable_accessor_is_rejected) {
    auto r = parseSemaAll(
        "module M; "
        "abstract class B "
        "  public abstract property P: int "
        "    get; "
        "    private set; "
        "  end P; "
        "end B; "
        "class D: B "
        "  public override property P: int get => 7; end P; "
        "end D;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasUnoverridableAccessorError(r));
}

// §12.5 (v0.376), "because the nearest overriding declaration leaves it out": the
// nested `Leaf` SEES the `private set` (§11.6), but its nearest overridden
// declaration, `Mid`, cannot and leaves it out, so `Leaf` cannot override it
// either.
BEZEL_TEST(sema_abstract_accessor_not_overridable_11266,
           nested_leaf_below_an_override_without_the_accessor_is_rejected) {
    auto r = parseSemaAll(
        "module M; "
        "abstract class B "
        "  public abstract property P: int "
        "    get; "
        "    private set; "
        "  end P; "
        "  public class Leaf: Mid "
        "    public override property P: int get => 8; end P; "
        "  end Leaf; "
        "end B; "
        "abstract class Mid: B "
        "  public override property P: int get => 7; end P; "
        "end Mid;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasUnoverridableAccessorError(r));
}

// A `private` property of a class above the abstract one is a distinct member
// (§12.2) and implements none of its accessors.
BEZEL_TEST(sema_abstract_accessor_not_overridable_11266,
           hidden_property_above_the_abstract_one_implements_no_accessor) {
    auto r = parseSemaAll(
        "module M; "
        "abstract class Root "
        "  private property P: int get => 1; set => do end; end P; "
        "end Root; "
        "abstract class B: Root "
        "  public abstract property P: int "
        "    get; "
        "    private set; "
        "  end P; "
        "end B; "
        "class D: B "
        "  public override property P: int get => 7; end P; "
        "end D;");
    BEZEL_EXPECT_TRUE(hasUnoverridableAccessorError(r));
}

// The same for an indexer, where the class declares no override at all.
BEZEL_TEST(sema_abstract_accessor_not_overridable_11266,
           hidden_indexer_above_the_abstract_one_does_not_implement_it) {
    auto r = parseSemaAll(
        "module M; "
        "abstract class Root "
        "  private property [i: int]: int get => 1; set => do end; end; "
        "end Root; "
        "abstract class B: Root "
        "  public abstract property [i: int]: int get; set; end; "
        "end B; "
        "class D: B "
        "end D;");
    BEZEL_EXPECT_TRUE(
        hasError(r, "does not implement inherited abstract member `indexer`"));
}

// The same for a property (§12.5, §12.2).
BEZEL_TEST(sema_abstract_accessor_not_overridable_11266,
           hidden_property_above_the_abstract_one_does_not_implement_it) {
    auto r = parseSemaAll(
        "module M; "
        "abstract class Root "
        "  private property P: int get => 1; set => do end; end P; "
        "end Root; "
        "abstract class B: Root "
        "  public abstract property P: int get; set; end P; "
        "end B; "
        "class D: B "
        "end D;");
    BEZEL_EXPECT_TRUE(
        hasError(r, "does not implement inherited abstract member `P`"));
}
