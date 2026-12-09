// fix #8557 — the compiler-provided per-enum tier is STATIC, so its receiver
// must NAME the enum type (§10.4 "Methods, properties, static members",
// v0.361; §11.3 / §12.1's ordinary "no member" reject).
//
// §10.4 (v0.361) declares the tier verbatim:
//
//   public static method FromUnderlyingOrNull(value: U): E?;
//   public static method FromNameOrNull(name: string): E?;
//   public static method NameOf(value: E): string;
//
// — every one of them `static`, so the receiver is the enum's TYPE NAME and
// never an instance of it. The two NEW members of the tier (`FromNameOrNull`
// / `NameOf`) got that rule in #3862's fix-forward (`1516fc13b`, review
// r42-rev-m10-3862 FINDING 2); `FromUnderlyingOrNull` — the OLDER member,
// whose exemption arm in `ExprTC::resolveMemberAccess` predates that fix —
// did not.
//
// MEASURED on the base (before this fix), with the issue's own repro
// (`var c := Color.Red; var x := c.FromUnderlyingOrNull(1);`):
//
//   p19_inst_fu.bzl:8:14: warning: internal: codegen cannot dispatch member
//     'FromUnderlyingOrNull' on receiver of type 'Color': permissive
//     acceptance (spec #3 / issue #605) admits this site but no concrete
//     member dispatch exists (lowerLocalDecl's zero-init fallback will
//     degrade the slot — #2477)
//   p19_inst_fu.bzl:8:14: warning: internal: lowerLocalDecl's initializer
//     expression failed to lower to a value for this local's slot (degraded
//     to a zero-initialized value) — #2434
//   False
//
// with `rc=0` — the program COMPILED and printed a SILENTLY WRONG value
// (`x` was `null`, so `x = Color.Green` was `False`, where the member
// denotes `Color.Green`: the constants are 0 and 1 in declaration order,
// §10.1). Sema's exemption arm (`targetType->kind == Enum`) is satisfied by
// an INSTANCE receiver too — an instance's TypeRef names the same
// declaration — so the access escaped the ordinary "no member" reject that
// §11.3 / §12.1 asks for, while codegen's own gate
// (`codegenEnumTypeNamedBy`, LlvmBackend_EnumMembers.hpp) requires the
// receiver to NAME the type and had no lowering for the instance shape.
//
// The fix puts sema's twin of that gate (`enumTypeNamedBy`) on
// `FromUnderlyingOrNull`'s exemption arm, exactly as #3862 did for the two
// sibling members — so the instance form is the ordinary REJECT again.
//
// The ADMITTING shapes (the type-name spelling, the module-qualified type
// name, and the instance members an enum really has — `ToString` and a
// declared instance method) stay admitted; they are the corpus candidates
// under this lane's probe directory, not gtest rows, because a control that
// a spec sentence decides is base-green on both arms.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {
// The issue's LITERAL repro (#8557), verbatim (newlines and all).
const char* kInstanceReceiverRepro =
    "module P;\n"
    "public enum Color\n"
    "  Red, Green;\n"
    "end Color;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var c := Color.Red;\n"
    "    var x := c.FromUnderlyingOrNull(1);\n"
    "    Console.WriteLine(x = Color.Green);\n"
    "  end Main;\n"
    "end Program;\n";
}  // namespace

// §10.4 declares `FromUnderlyingOrNull` `static`, so `c.FromUnderlyingOrNull(1)`
// — an INSTANCE receiver — is not a member access the language admits: the
// ordinary "no member" reject (§11.3 / §12.1) is the answer. Before the fix
// the access was exempted from that reject and the program compiled to a
// silently wrong value (the zero-init fallback, #2434 / #2477).
BEZEL_TEST(sema_enum_static_member_instance_receiver_8557,
           from_underlying_or_null_rejects_an_instance_receiver) {
    auto r = runAot(kInstanceReceiverRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no member `FromUnderlyingOrNull` on type `Color`"));
}
