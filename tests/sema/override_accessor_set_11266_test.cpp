// #11266 (§12.1, "Accessors of an override", v0.376): an override of a property or an
// indexer declares the accessors of the overridden member, and no others. An
// override without the base member's getter left the getter's vtable slot empty, so
// a read through a reference of the base type called address 0.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

bool hasAccessorSetError(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("accessor set") == std::string::npos) continue;
        if (d.message.find("`get` accessor") == std::string::npos) continue;
        return true;
    }
    return false;
}

bool hasSetterFormError(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("setter form") == std::string::npos) continue;
        return true;
    }
    return false;
}

}  // namespace

// The issue's own repro.
BEZEL_TEST(override_accessor_set_11266,
           issue_repro_override_set_only_rejected_spec_12_1) {
    auto r = runAot(
        "module M; "
        "public class A11266 "
        "  protected _i: int := 5; "
        "  public virtual property P: int "
        "    get => _i; "
        "    set => _i := value; "
        "  end P; "
        "end A11266; "
        "public class B11266: A11266 "
        "  public override property P: int "
        "    set => _i := value + 1; "
        "  end P; "
        "end B11266; "
        "public class Program11266 "
        "  public static method Main(): int "
        "    using var b := new B11266(); "
        "    var a: A11266 := b; "
        "    a.P := 7; "
        "    return a.P; "
        "  end Main; "
        "end Program11266;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasAccessorSetError(r));
    BEZEL_EXPECT_TRUE(
        r.diagnostics.diagnostics().size() > 0 &&
        r.diagnostics.diagnostics()[0].message.find("§12.1") !=
            std::string::npos);
}

// The same for an indexer (§23.4).
BEZEL_TEST(override_accessor_set_11266,
           indexer_override_set_only_rejected_spec_12_1) {
    auto r = runAot(
        "module M; "
        "public class AIdx11266 "
        "  protected _v: int := 5; "
        "  public virtual property [i: int]: int "
        "    get => _v; "
        "    set => _v := value; "
        "  end; "
        "end AIdx11266; "
        "public class BIdx11266: AIdx11266 "
        "  public override property [i: int]: int "
        "    set => _v := value + 1; "
        "  end; "
        "end BIdx11266; "
        "public class ProgramIdx11266 "
        "  public static method Main(): int "
        "    using var b := new BIdx11266(); "
        "    var a: AIdx11266 := b; "
        "    a[0] := 7; "
        "    return a[0]; "
        "  end Main; "
        "end ProgramIdx11266;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasAccessorSetError(r));
}

// §12.1: the rule "holds for an override of an `abstract` member too". The base
// accessor has no body, so the error does not suggest `get => base.P;`.
BEZEL_TEST(override_accessor_set_11266,
           abstract_base_override_set_only_rejected_spec_12_1) {
    auto r = runAot(
        "module M; "
        "public abstract class AAbs11266 "
        "  public abstract property P: int "
        "    get; "
        "    set; "
        "  end P; "
        "end AAbs11266; "
        "public class BAbs11266: AAbs11266 "
        "  public override property P: int "
        "    set => 0; "
        "  end P; "
        "end BAbs11266; "
        "public class ProgramAbs11266 "
        "  public static method Main(): int "
        "    using var b := new BAbs11266(); "
        "    return 0; "
        "  end Main; "
        "end ProgramAbs11266;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasAccessorSetError(r));
    bool asksForImplementation = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("the base accessor is abstract") !=
            std::string::npos) {
            asksForImplementation = true;
        }
    }
    BEZEL_EXPECT_TRUE(asksForImplementation);
}

// §12.1: "The rule reads the nearest overridden declaration".
BEZEL_TEST(override_accessor_set_11266,
           chain_override_drops_getter_rejected_spec_12_1) {
    auto r = runAot(
        "module M; "
        "public class ACh11266 "
        "  protected _i: int := 5; "
        "  public virtual property P: int "
        "    get => _i; "
        "    set => _i := value; "
        "  end P; "
        "end ACh11266; "
        "public class BCh11266: ACh11266 "
        "  public override property P: int "
        "    get => _i; "
        "    set => _i := value; "
        "  end P; "
        "end BCh11266; "
        "public class CCh11266: BCh11266 "
        "  public override property P: int "
        "    set => _i := value + 1; "
        "  end P; "
        "end CCh11266; "
        "public class ProgramCh11266 "
        "  public static method Main(): int "
        "    using var c := new CCh11266(); "
        "    return 0; "
        "  end Main; "
        "end ProgramCh11266;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasAccessorSetError(r));
}

// §12.1: "a plain `set` and a `set(owned)` do not override each other".
BEZEL_TEST(override_accessor_set_11266,
           setter_form_owned_mismatch_rejected_spec_12_1) {
    auto r = runAot(
        "module M; "
        "public class Box11266 "
        "end Box11266; "
        "public class ASet11266 "
        "  protected owned _b: Box11266 := new Box11266(); "
        "  public virtual property P: Box11266 "
        "    get => _b; "
        "    set(owned) => do end; "
        "  end P; "
        "end ASet11266; "
        "public class BSet11266: ASet11266 "
        "  public override property P: Box11266 "
        "    get => _b; "
        "    set => do end; "
        "  end P; "
        "end BSet11266; "
        "public class ProgramSet11266 "
        "  public static method Main(): int "
        "    using var b := new BSet11266(); "
        "    return 0; "
        "  end Main; "
        "end ProgramSet11266;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasSetterFormError(r));
}
