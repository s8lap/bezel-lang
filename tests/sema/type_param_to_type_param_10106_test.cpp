// Regression tests for issue #10106 — inside a generic EXTENSION block, the
// mixed-vocabulary type-parameter pair was still left alone when the SPELLING
// belongs to both vocabularies at DIFFERENT argument positions.
//
// §26.4 *Type-parameter binding* (v0.361): the head's bare identifiers bind
// fresh block parameters "always, shadowing any same-named type in scope", so
// the block's parameter at argument position `i` is the extended type's own
// parameter at position `i`. §14.1 *Type-parameter names*: a member's own type
// parameter is its own. §5.1 lists no conversion between two type parameters
// and §3.6 rule 2 checks the body under the weakest assumption, so a value of
// one at the other is a compile error AT THE DECLARATION.
//
// The compiler keeps the block's names in the block's own text and the
// EXTENDED type's names in the member-access substitution (`this.a` over
// `class Pair<K, V>` reads as `K`). #10072 compared the two by argument
// position but left a spelling shared by both vocabularies alone. The fix
// attributes the spelling by its BINDER: the declaration that owns the type
// (a member signature of the extended type = the extended type's parameter;
// a member signature of another block = that block's head; otherwise the
// block's own text = the method's, then the block's, scope), compared by
// pointer — never by a source offset (see tests/module/
// xmod_extension_permuted_head_10106_test.cpp for the cross-module rows).
//
// Cite: spec §26.4 *Type-parameter binding*, §14.1, §5.1, §3.6 rule 2, v0.361.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <cstdint>
#include <regex>
#include <sstream>
#include <string>

using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program is rejected, with the arm's wording, at exactly the expected
// line:column — ONE diagnostic.
//
// The AOT harness packs the driver's whole stderr into ONE `Diagnostic` at
// `SourceLocation{}` (see support/aot_support.hpp), so each real diagnostic's
// `<path>:<line>:<col>: ` prefix lives in the MESSAGE TEXT — it is parsed
// there, one output line at a time.
//
// The wording names the two type parameters in the BLOCK's vocabulary — the
// block's `P` (the extended type's `K` at argument position 0) and the
// block's `Q` — because those are the two type parameters OF THE BLOCK, and
// §5.1's row is about two type parameters of one declaration.
void expectRejected(const std::string& program, const char* fromParam,
                    const char* toParam, std::uint32_t line,
                    std::uint32_t column) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    const std::string needle =
        std::string("the type parameter `") + fromParam +
        "` is not implicitly convertible to the type parameter `" + toParam +
        "`";
    std::size_t n = 0;
    std::uint32_t gotLine = 0, gotColumn = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string text;
        while (std::getline(in, text)) {
            std::smatch m;
            if (!std::regex_match(text, m, kLoc)) continue;
            if (m[3].str().find(needle) == std::string::npos) continue;
            if (n++ == 0) {
                gotLine = static_cast<std::uint32_t>(std::stoul(m[1].str()));
                gotColumn = static_cast<std::uint32_t>(std::stoul(m[2].str()));
            }
        }
    }
    BEZEL_EXPECT_EQ(n, std::size_t(1));
    BEZEL_EXPECT_EQ(gotLine, line);
    BEZEL_EXPECT_EQ(gotColumn, column);
}

}  // namespace

// (1) The head permutes the extended type's names: `this.a` is Pair's K at
// position 0 = the block's `V`; the block's `K` is at position 1.
BEZEL_TEST(type_param_to_type_param_10106, permuted_head_expression_body_rejected_spec_26_4) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<V, K>
  public method F(): K => this.a;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "V", "K", 8, 27);
}

// (2) The method's own `K` (§14.1) at the block's `Q`.
BEZEL_TEST(type_param_to_type_param_10106, method_own_param_shares_extended_name_rejected_spec_14_1) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<P, Q>
  public method F<K>(x: K): Q => x;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "K", "Q", 8, 34);
}

// (2') this.a (the extended K = the block's P) at the method's own `K`.
BEZEL_TEST(type_param_to_type_param_10106, extended_param_at_method_own_param_of_same_name_rejected_spec_14_1) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<P, Q>
  public method F<K>(x: K): K => this.a;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "P", "K", 8, 34);
}

// (3) A LOCAL's annotation in a permuted block: `this.a` is Pair's K at
// position 0 = the block's `V`; the annotation `K` is the block's position-1
// parameter. The annotation is the block's own text (§26.4: the block's scope
// resolves it), the field's type is the extended type's member signature.
BEZEL_TEST(type_param_to_type_param_10106, permuted_head_local_annotation_rejected_spec_26_4) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<V, K>
  public method F(): int
    var t: K := this.a;
    return 1;
  end;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "V", "K", 9, 17);
}

// (4) ANOTHER block's member: `extension Pair<K, X>` binds its `K` at
// position 0, so `this.G()` is the type at position 0 — the calling block's
// `V` (§26.4: a member's block parameters are "bound by the receiver at a
// call"). Returned at the calling block's `K` (position 1) it is refused.
BEZEL_TEST(type_param_to_type_param_10106, other_block_member_at_other_position_rejected_spec_26_4) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<K, X>
  public method G(): K => this.a;
end;
extension Pair<V, K>
  public method F(): K => this.G();
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "V", "K", 11, 27);
}
