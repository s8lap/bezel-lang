// Regression tests for issue #10145 — inside a generic EXTENSION block, a type
// parameter NESTED in a generic argument of a member signature was compared by
// NAME, not by its binder's argument position, so the verdict was inverted
// both ways: the correct `Array<K>` was rejected and the wrong `Array<V>`
// admitted.
//
// §26.4 *Type-parameter binding* (v0.361): the head's bare identifiers bind
// fresh block parameters "always, shadowing any same-named type in scope",
// bound positionally by the receiver, and "The binding rule applies at any
// nesting depth". Under `extension Pair<V, K>` over `class Pair<K, V>` the
// block's `K` is Pair's `V` (argument position 1), so Pair's member
// `Arr(): owned Array<V>` yields the block's `Array<K>`. §5.1 lists no
// conversion between two type parameters, and a generic instantiation
// converts only at identical type arguments, so `Array<block V>` is a
// different type.
//
// #10072 / #10106 decided the TOP-LEVEL type-parameter pair by binder
// (`typeParamIdentity`); this extends the same identity to type parameters
// nested in type arguments.
//
// Cite: spec §26.4 *Type-parameter binding*, §5.1, v0.361.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <cstdint>
#include <regex>
#include <sstream>
#include <string>

using bezel::test::runAot;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program is rejected with the nested-argument wording at exactly
// `line:column` — ONE diagnostic. The AOT harness packs the driver's whole
// stderr into one `Diagnostic`, so each real diagnostic's
// `<path>:<line>:<col>: ` prefix is parsed out of the message text.
void expectRejected(const std::string& program, const char* name,
                    const char* sourceBlockName, const char* targetBlockName,
                    std::uint32_t line,
                    std::uint32_t column) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    const std::string needle = std::string("the source's `") + name +
                               "` is the block's `" + sourceBlockName +
                               "` and the target's is the block's `" +
                               targetBlockName + "`";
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

// The admitted rows of a PERMUTED head compile the block and run a program
// that does not CALL its member: calling it reads the receiver's type
// arguments by name in codegen and returns a wrong value or crashes — a
// separate, pre-existing codegen defect (#10151; the top-level `F(): K =>
// this.b` shape fails the same way on the base). What #10145 decides is the
// §5.1 verdict at the declaration, which these rows pin. The RENAMED head
// (row 7) and the argument row (5) run their members.
void expectRuns(const std::string& program, int exitCode) {
    auto r = runAot(program);
    if (!r.ran) std::fprintf(stderr, "%s", diagnosticText(r).c_str());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
}

// The extended type: `Arr()` returns its own `V` nested in `Array<…>`,
// `Swap()` both parameters permuted in `Pair<…>`, `Put()` takes `Array<V>`.
const char* kPair = R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
  public method Arr(): owned Array<V>
    var r := new Array<V>();
    r.Add(this.b);
    r.Add(this.b);
    return r;
  end Arr;
  public method Swap(): owned Pair<V, K> => new Pair<V, K>(this.b, this.a);
  public method Put(x: Array<V>): int => x.Count;
end Pair;
)BZ";

}  // namespace

// (1) The issue's literal repro, the ADMITTED half: Pair's `V` is position 1,
// the permuted block's `K`.
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_nested_array_return_admitted_spec_26_4) {
    expectRuns(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): owned Array<K> => this.Arr();
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 7;
  end Main;
end C;
)BZ",
               7);
}

// (2) The issue's literal repro, the REJECTED half: the block's `V` is
// position 0 (Pair's `K`), not Pair's `V`.
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_nested_array_return_rejected_spec_26_4) {
    expectRejected(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): owned Array<V> => this.Arr();
end;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "V", "K", "V", 16, 40);
}

// (3) The issue's `Swap()` shape, admitted: Pair's `<V, K>` is the block's
// `<K, V>`.
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_swapped_pair_return_admitted_spec_26_4) {
    expectRuns(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): owned Pair<K, V> => this.Swap();
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(9, "s");
    return 9;
  end Main;
end C;
)BZ",
               9);
}

// (4) The `Swap()` shape, rejected: the wrong `Pair<V, K>` spelling.
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_swapped_pair_return_rejected_spec_26_4) {
    expectRejected(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): owned Pair<V, K> => this.Swap();
end;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "V", "K", "V", 16, 42);
}

// (5) The ARGUMENT direction: the block's `Array<K>` at Pair's `Array<V>`
// parameter is the same type (admitted) ...
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_nested_array_argument_admitted_spec_26_4) {
    expectRuns(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(y: Array<K>): int => this.Put(y);
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    var ys := new Array<string>();
    ys.Add("a");
    ys.Add("b");
    ys.Add("c");
    return p.F(ys);
  end Main;
end C;
)BZ",
               3);
}

// (6) ... and the block's `Array<V>` there is not (rejected; the source is
// the block's own text, the target the extended type's signature).
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_nested_array_argument_rejected_spec_26_4) {
    expectRejected(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(y: Array<V>): int => this.Put(y);
end;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "V", "V", "K", 16, 49);
}

// (7) A RENAMED head (`extension Pair<P, Q>`): Pair's `V` is position 1, the
// block's `Q`, and the name-keyed comparison refused the same type.
BEZEL_TEST(nested_type_param_extension_10145, renamed_head_nested_array_return_admitted_spec_26_4) {
    expectRuns(std::string(kPair) + R"BZ(extension Pair<P, Q>
  public method F(): owned Array<Q> => this.Arr();
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    var xs := p.F();
    return xs.Count + 3;
  end Main;
end C;
)BZ",
               5);
}

// (8) A LOCAL annotation in a permuted block, admitted.
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_nested_local_annotation_admitted_spec_26_4) {
    expectRuns(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): int
    var x: Array<K> := this.Arr();
    return x.Count + 1;
  end;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 3;
  end Main;
end C;
)BZ",
               3);
}

// (9) A LOCAL annotation in a permuted block, rejected.
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_nested_local_annotation_rejected_spec_26_4) {
    expectRejected(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): int
    var x: Array<V> := this.Arr();
    return x.Count;
  end;
end;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "V", "K", "V", 17, 24);
}

// (10) A VARIANCE-site conversion across two built-in heads: Pair's
// `Array<V>` is the block's `Array<K>`, which converts to `IEnumerable<K>`
// (stdlib §4.4) ...
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_array_to_ienumerable_admitted_spec_26_4) {
    expectRuns(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): int
    var e: IEnumerable<K> := this.Arr();
    return 0;
  end;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 4;
  end Main;
end C;
)BZ",
               4);
}

// (11) ... and not to `IEnumerable<V>` (the block's `V` is Pair's `K`).
BEZEL_TEST(nested_type_param_extension_10145, permuted_head_array_to_ienumerable_rejected_spec_26_4) {
    expectRejected(std::string(kPair) + R"BZ(extension Pair<V, K>
  public method F(): int
    var e: IEnumerable<V> := this.Arr();
    return 0;
  end;
end;
class C
  public static method Main(): int
    return 0;
  end Main;
end C;
)BZ",
                   "V", "K", "V", 17, 30);
}
