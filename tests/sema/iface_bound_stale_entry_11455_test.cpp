// Regression test for #11455 (since #11309): the table of
// sema/IfaceBound.hpp is keyed by the address of an AST node, and within one
// compilation a call can get the address of a call that is gone. An importer
// parses the body of a generic method again and frees the copy that it does not
// take. The new call then read the interface of the old one, and a valid
// `v.Area()` was refused as a call of a built-in interface's member. Whether it
// happened depended on the allocator, so this test puts the old entries there
// itself.
//
// Spec §14.2: a member of a type parameter is read at its bound; §22: any other
// call is a call of the receiver's own member.

#include <memory>
#include <string_view>

#include "ast/Node.hpp"
#include "lexer/Lexer.hpp"
#include "parser/Parser.hpp"
#include "sema/ExprTypecheck.hpp"
#include "sema/IfaceBound.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SymbolCollection.hpp"
#include "sema/TypeResolution.hpp"
#include "support/Diagnostic.hpp"
#include "test_harness.hpp"

namespace {

using namespace bezel;

// The call that is the body of `method` in `file`.
const ast::CallExpr* bodyCall(const ast::SourceFile& file,
                              std::string_view method) {
    for (const auto& top : file.topDecls) {
        const auto* type = dynamic_cast<const ast::TypeDecl*>(top.get());
        if (!type) continue;
        for (const auto& member : type->members) {
            const auto* decl = dynamic_cast<const ast::MethodDecl*>(member.get());
            if (decl && decl->name == method)
                return dynamic_cast<const ast::CallExpr*>(decl->exprBody.get());
        }
    }
    return nullptr;
}

}  // namespace

BEZEL_TEST(iface_bound_stale_entry_11455,
           a_call_does_not_read_the_bound_of_an_earlier_node_spec_14_2) {
    constexpr std::string_view source =
        "module M; "
        "public class S public method Area(): int => 7; end S; "
        "public static class P "
        "  public static method Go(s: S): int => s.Area(); "
        "end P;";
    DiagnosticEngine diags;
    Lexer lexer(source, diags);
    Parser parser(lexer, diags);
    const std::unique_ptr<ast::SourceFile> file = parser.parseCompilationUnit();
    BEZEL_EXPECT_TRUE(file != nullptr);
    if (!file) return;
    sema::SemaContext ctx(diags);
    sema::collectSymbols(*file, ctx);
    sema::resolveTypes(*file, ctx);

    const ast::CallExpr* call = bodyCall(*file, "Go");
    BEZEL_EXPECT_TRUE(call != nullptr);
    if (!call) return;
    sema::clearIfaceBounds();
    const sema::TypeRef* old = ctx.makeTypeRef();
    sema::setIfaceBound(call, old);
    sema::setIfaceBound(call->callee.get(), old);

    sema::typecheckExpressions(*file, ctx);
    BEZEL_EXPECT_FALSE(diags.hasErrors());
    BEZEL_EXPECT_TRUE(sema::ifaceBound(call) == nullptr);
    BEZEL_EXPECT_TRUE(sema::builtinFace(*call->callee) == nullptr);
    sema::clearIfaceBounds();
}
