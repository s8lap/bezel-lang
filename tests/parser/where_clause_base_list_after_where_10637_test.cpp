// Issue #10637 — a base list that FOLLOWS a `where` clause (Appendix A.3,
// §11.2, v0.361).
//
// Appendix A.3's declaration productions put the inheritance list BEFORE the
// generic-constraint list:
//
//   InterfaceDecl ::= Visibility? "interface" Identifier GenericParams?
//                     Inheritance?
//                     GenericConstraints*
//                     InterfaceMember* "end" Identifier? ";"
//
// so a base list cannot follow a `where` clause: the inheritance region is
// CLOSED before the constraint region opens. The compiler reads the
// inheritance list before the constraint region (`Parser::parseInheritance`
// runs before `Parser::parseGenericConstraints`, src/parser/Parser_Decls.cpp
// :499 / :501), so the `:` after a `where` clause is not an `InheritItem` at
// all: it falls through to the MEMBER parser, which reported the fault in the
// declaration's HEADER as a fault in its MEMBERS:
//
//   expected 'method', 'property', 'event', or 'static method'/'static
//   operator' (§11.8) in interface body
//
// The rows below are RED on the base: the base REJECTS the `:`-spelling of a
// base list after a `where` clause, but with the member parser's message; the
// fix replaces that with a diagnostic that names the rule, and makes the
// declaration owe ONE report rather than one per token.
//
// The COMMA-leading spelling of the same shape (`, IDisposable` after a
// `where` clause) is NOT this case: Appendix A.3's `GenericConstraints ::=
// "where" Identifier ":" Constraint ("," Constraint)* ","?` makes the comma a
// CONSTRAINT separator, so `where E: class, IDisposable` is the ordinary
// combined-constraint form (§14.2) and stays admitted — see the corpus
// candidates for that control.
//
// This file tests the parser-level diagnostic in isolation (fast, no codegen).
// Every program is written with explicit newlines: the fragments are
// concatenated verbatim, so a line without its "\n" would run the next
// fragment into it (`"IDisposable" "end IFoo;"` lexes as ONE identifier).

#include <string>

#include "support/parse_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAll;

namespace {

// The diagnostic #10637's fix introduces.
const char* kBaseAfterWhere =
    "a base list cannot follow a `where` clause";

bool diagContains(const bezel::test::ParseResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

// How many ERRORS carry `needle`.
int errorsWith(const bezel::test::ParseResult& r, const std::string& needle) {
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            ++n;
    return n;
}

}  // namespace

// The issue's own repro shape (pK_base_after_where): an own-line `where`
// clause and a base list after it.
BEZEL_TEST(parser_where_base_list_after_where_10637,
           interface_base_list_after_where_clause_rejected) {
    auto r = parseAll(
        "module M;\n"
        "public interface IFoo: IEquatable<int>\n"
        "  where E: class\n"
        "  : IDisposable\n"
        "end IFoo;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // ONE report for the fault, and it names the rule.
    BEZEL_EXPECT_EQ(errorsWith(r, kBaseAfterWhere), 1);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), 1);
    // The member parser's message — which named the interface's MEMBERS for a
    // fault in its HEADER — is gone.
    BEZEL_EXPECT_FALSE(diagContains(r, "in interface body"));
}

// The same-line spelling of the same shape (pM_sameline_base_after_where).
BEZEL_TEST(parser_where_base_list_after_where_10637,
           same_line_base_list_after_where_clause_rejected) {
    auto r = parseAll(
        "module M;\n"
        "public interface IFoo: IEquatable<int> where E: class\n"
        "  : IDisposable\n"
        "end IFoo;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(errorsWith(r, kBaseAfterWhere), 1);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), 1);
    BEZEL_EXPECT_FALSE(diagContains(r, "in interface body"));
}

// A class declaration: the same rule, the same diagnostic (the base list is
// the header's, whatever the declaration kind). The member parser here drew
// "expected member visibility (public, private, internal, or protected) or
// member-kind keyword (method, constructor, destructor)" — one report PER
// TOKEN of the ill-formed base list.
BEZEL_TEST(parser_where_base_list_after_where_10637,
           class_base_list_after_where_clause_rejected) {
    auto r = parseAll(
        "module M;\n"
        "public interface IBase end IBase;\n"
        "public class C: IBase\n"
        "  where E: class\n"
        "  : IBase\n"
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(errorsWith(r, kBaseAfterWhere), 1);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), 1);
    BEZEL_EXPECT_FALSE(diagContains(r, "expected member visibility"));
}

// The class-with-a-primary-constructor branch reads its base list through a
// different parser path (`decl->baseTypes` is filled inline, and the first
// base may carry a base-constructor argument list) — the rule is the header's
// either way.
BEZEL_TEST(parser_where_base_list_after_where_10637,
           primary_ctor_class_base_list_after_where_clause_rejected) {
    auto r = parseAll(
        "module M;\n"
        "public interface IBase end IBase;\n"
        "public class C(x: int): IBase\n"
        "  where E: class\n"
        "  : IBase\n"
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(errorsWith(r, kBaseAfterWhere), 1);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), 1);
    BEZEL_EXPECT_FALSE(diagContains(r, "expected member visibility"));
}

// A record declaration: the same header rule (Appendix A.3's RecordDecl puts
// `Inheritance?` before `GenericConstraints*` too).
BEZEL_TEST(parser_where_base_list_after_where_10637,
           record_base_list_after_where_clause_rejected) {
    auto r = parseAll(
        "module M;\n"
        "public interface IBase end IBase;\n"
        "public record R: IBase\n"
        "  where E: class\n"
        "  : IBase\n"
        "end R;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(errorsWith(r, kBaseAfterWhere), 1);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), 1);
    BEZEL_EXPECT_FALSE(diagContains(r, "expected member visibility"));
}
