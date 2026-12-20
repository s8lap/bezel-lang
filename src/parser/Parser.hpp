#pragma once

// Parser: turns a token stream into an AST. Derives from the grammar in
// Appendix A and the construct-level rules across §9–§27.
//
// Recursive descent with one token of lookahead. The parser pulls tokens from
// the Lexer on demand via `advance()`; the next-to-be-consumed token lives in
// `current_`. Errors are reported to the diagnostic engine and the parser
// attempts to recover; for slice 1 (module declarations) recovery is minimal.

#include <cstddef>
#include <deque>
#include <memory>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "lexer/Lexer.hpp"
#include "lexer/Token.hpp"
#include "support/Diagnostic.hpp"

namespace bezel {

// per §22.12 (v0.343): the outcome of the generics-vs-less-than scan.
//
// `None`  — the `<` does NOT open generic arguments; it stays the relational
//           operator.
// `Dot`   — the closing `>` is followed by `.`: the chain continues, so the
//           type arguments belong to a TYPE (a chain-head receiver, or a
//           nested type reached through a dotted segment — §11.6).
// `Other` — the closing `>` is followed by one of §22.12's other seven
//           successors: the type arguments belong to a METHOD (an explicit
//           type-argument list, §14.1 / §27.6).
enum class GenericArgsCloser {
    None,
    Dot,
    Other,
};

class Parser {
public:
    Parser(Lexer& lexer, DiagnosticEngine& diagnostics);

    // §2.4: parses a complete compilation unit. Always returns a non-null
    // SourceFile (even on errors) so later phases can inspect the
    // partial result.
    std::unique_ptr<ast::SourceFile> parseCompilationUnit();

    // fix #10536 (§22.10 / §22.5 / §15.4, v0.361): parse ONE expression from
    // the current position, for a caller that holds an expression's SOURCE
    // TEXT rather than a whole compilation unit.
    //
    // The module loader re-materializes an imported §22.10 primary-
    // constructor parameter's default-value EXPRESSION this way: the
    // dependency's metadata carries the default's text, and the importing
    // compilation lowers the parsed expression exactly as the defining module
    // lowered its own literal (§22.5 "Where a default is evaluated" — the
    // default is evaluated by the callee, or by code generated at the call
    // site against the callee's signature, at the implementation's choice).
    // The interpolation-hole path (`Parser::splitInterpolation`) already
    // parses one expression out of a text slice with a sub-parser; this is
    // the same capability, reached from outside the class.
    //
    // The returned AST's `std::string_view` members (a literal's text, an
    // operator's spelling) point into the LEXER's source buffer, so the
    // caller must keep that buffer alive for as long as the AST lives — the
    // same discipline `splitInterpolation` documents for its `exprSource`.
    //
    // Returns null when the text is not EXACTLY one expression: an empty
    // parse, or trailing text the expression parse stopped before. The
    // caller decides what to do about that (the module loader reports it
    // loudly — §2.8.2 clause 2).
    std::unique_ptr<ast::Expr> parseSingleExpression() {
        std::unique_ptr<ast::Expr> e = parseExpression();
        if (!e) return nullptr;
        if (current_.kind != TokenKind::EndOfFile) return nullptr;
        return e;
    }

private:
    // Recursive-descent primitives.
    void advance();
    const Token& peek() const { return current_; }
    // Multi-token lookahead. `peekAt(0)` is `current_`; `peekAt(k)` returns
    // the k-th token beyond it. The buffer is lazily filled and drained by
    // `advance()`. Use sparingly: the parser is one-token-lookahead almost
    // everywhere; buffered lookahead exists for constructs that can't be
    // disambiguated locally (e.g. `(...) => …` lambda vs. parenthesised
    // expression, see parsePrimaryExpression).
    const Token& peekAt(std::size_t k);
    const Token& peekNext() { return peekAt(1); }
    bool isKeyword(std::string_view text) const;
    bool isPunctuator(std::string_view text) const;
    bool consumeKeyword(std::string_view text);
    bool consumePunctuator(std::string_view text);

    // §1.3 / §17.13 / A.1 / B.1 (v0.244, proposal 0083; #3049): the bare `_`.
    // A.1 splits the Identifier production (`Letter IdentCont* | "_"
    // IdentCont+`), so the lexer hands the bare token back as its own kind and
    // NO declaration-name slot can ever match it. `atDiscard()` is the test.
    bool atDiscard() const { return current_.kind == TokenKind::Discard; }
    // Report `_` in a declaration-name slot and CONSUME it (so one `_` does
    // not cascade into a run of follow-on syntax errors, exactly as the
    // Appendix-B.1 keyword-in-a-name-slot recovery does). `what` names the
    // slot ("field", "parameter", …); `remedy` replaces the default
    // "choose a name" tail when the position has a specific sanctioned form.
    // §17.13's rejected-position list requires the diagnostic to name the
    // sanctioned forms, which is what `remedy` carries.
    void reportDiscardNotDeclarable(std::string_view what,
                                    std::string_view remedy = {});
    // §1.4 / Appendix B.1 (v0.361): a reserved word used as a NAME. The word
    // is reported at its own token (the construct the author wrote) and the
    // slot's own noun ("a parameter", "a lambda parameter", "a positional
    // field") names the slot, so the diagnostic says what the word was used
    // as (issues #9955, #9971).
    void reportReservedWordName(std::string_view word, std::string_view slot);
    // The same report for a name that BINDS in the scope being parsed: the
    // word is remembered for the declaration being parsed, so a later use of
    // the same word in expression position reads the name the declaration
    // introduced instead of cascading "expected expression" at every use in
    // the body (issue #9955).
    void reportReservedWordBindingName(std::string_view word,
                                       std::string_view slot);
    // §1.4 / Appendix B.1 (v0.361): REMEMBER a reserved word a name slot
    // reported as a NAME, so a later use of the same word in expression
    // position reads the name the declaration introduced instead of cascading
    // "expected expression" at every use in the body (issues #9955, #9983).
    //
    // A keyword that BEGINS AN EXPRESSION FORM OF ITS OWN keeps that reading
    // and is therefore NOT remembered: A.5's NewExpr (`new Type "(" … ")"`),
    // A.7's LambdaExpr (`lambda "(" … ")" => …`) and its `async` prefix commit
    // at the first token, so remembering one of them would steal its reading.
    // A.7's MarkedTransfer (`owned Identifier`, §28.8.1) is the one such form
    // the USE site already guards, so `owned` IS remembered and a bare
    // `owned` reads the name.
    void rememberReservedWordName(std::string_view word);
    // The companion test for `reportReservedWordBindingName`: is `word` a
    // reserved word the current declaration already reported as a name? Only
    // the words a slot's own MODIFIER branch can swallow are ever recorded,
    // so a keyword that begins an expression form of its own is never in the
    // set.
    bool isReservedWordName(std::string_view word) const;
    // A.4 `ArgModifiers ∈ { ref | out var? | out using var | scoped }`: true
    // iff the token AFTER the current one can only be the PAYLOAD of a
    // call-site argument modifier — the argument's expression (an
    // Identifier) or the marker's own `var` / `using` forms. A reserved word
    // in that position is the MARKER (`out <ident>`), not the name the
    // declaration introduced, so the legal call-site spelling stays legal
    // (issue #9971).
    bool argumentModifierPayloadFollows();
    // §22.3 / A.4 / A.7: the MODIFIER vocabulary of a parameter declaration —
    // `ref`, `out` (with A.7's `"out" "owned"?` compound) and `owned`. True
    // iff the current token is one of those words AND a NAME can follow it —
    // the name it would modify (an Identifier) or the bare ignore `_`. A
    // modifier is always followed by the name it modifies, so the word is the
    // NAME exactly when no name follows it: `out: int` (the word followed by
    // the ':' of its own field) names a field, `out x` modifies one.
    //
    // A RUN of modifier words (`ref out body`, issue #10015) is the modifier
    // too: the words in SEQUENCE, with a NAME following the last of them.
    bool parameterModifierFollowsName();
    // §22.3 / A.4 / A.5 / A.7 (v0.361, #10086, #10132): the MODIFIER RUN of a
    // parameter declaration — the number of §22.3 modifier WORDS at the
    // current token. The words are `ref` / `out` / `owned` in sequence, plus
    // the contextual `scoped` (Appendix B.2).
    //
    // The SLOTS' own rules differ, so the SLOT is a PARAMETER and there is
    // ONE mechanism (issue #10132):
    //
    //  - `Named` — A.4's method slot and A.7's lambda slot: the contextual
    //    `scoped` is the modifier exactly when a NAME follows it (an
    //    Identifier or the bare ignore `_`), and the name slot holds ONE
    //    word.
    //  - `FunctionType` — A.5's function-type slot: the contextual `scoped`
    //    is the modifier exactly when the next token can BEGIN a
    //    FuncParamType (an Identifier, `(` or `[`), and the name slot is
    //    OPTIONAL and may be a bare NamedType.
    enum class ModifierSlot {
        Named,
        FunctionType,
    };
    std::size_t parameterModifierRunLength(ModifierSlot slot);
    // §22.3 (v0.361, #10086): an ILL-ORDERED modifier RUN — two or more
    // modifier words that are not the `out owned` compound, with a NAME
    // behind the last of them. A.4's `ParamModifiers ::= "ref" | "out"
    // "owned"? | "owned" | "scoped"` (and A.5's FuncParamMods, the set A.7's
    // `LambdaParam` uses) admit ONE modifier: §22.3 — "The combination `out
    // owned` is the only modifier compound; the others are mutually
    // exclusive." So the pair is the mistake, and the name behind it is the
    // name (the name slot holds ONE word, so the pair cannot be its content).
    //
    // A.5's name slot is OPTIONAL and may be a bare NamedType, so THAT slot's
    // test is an IDENTIFIER behind the run — the name (`x: int`) or the
    // NamedType (`Holder`) — while a bare type behind it (`int`) is not
    // (issue #10132).
    bool parameterModifierRunIsIllOrdered(ModifierSlot slot);
    // The A.4 / A.7 reading of the test above — the shared call sites keep
    // their own spelling.
    bool parameterModifierRunIsIllOrdered() {
        return parameterModifierRunIsIllOrdered(ModifierSlot::Named);
    }
    // Reports an ill-ordered modifier run as ONE diagnostic AT its FIRST word,
    // naming the words the author wrote, and CONSUMES the whole run, so the
    // NAME behind it still parses and the parameter list does not cascade.
    void reportIllOrderedModifierRun(ModifierSlot slot, const char* slotName);
    // The A.4 / A.7 spelling of the reporter above.
    void reportIllOrderedModifierRun(const char* slotName) {
        reportIllOrderedModifierRun(ModifierSlot::Named, slotName);
    }
    // §22.3 / Appendix A.3 (v0.361, #9993): a parameter MODIFIER written in a
    // slot that admits none. A.3's `PositionalField ::= Identifier ":" Type`
    // carries no modifier — §28.1's list of the positions `owned` may appear
    // in does not include a record's positional field (§9.7), and `ref` /
    // `out` are §22.3's parameter modifiers, which a field is not. The word
    // is reported AT the modifier and CONSUMED, so the name that follows
    // still parses and the slot does not cascade into follow-on errors.
    void reportPositionalFieldModifier(
        const char* slot = "a positional field");
    // A.6 `DiscardStmt ::= "_" ":=" Expression ";"` (§17.13). current_ is the
    // `_` token; §17.13 states the form "is recognized lexically by the
    // leading `_` token", which since v0.244 is the ONLY way to reach it —
    // `_` is not an expression, so no leading-expression recovery exists.
    // `semicolonOptional` is set in case/when arm-body position, where §19.7
    // lets `,`/`end` terminate the arm directly. Returns null (having consumed
    // the `_`) when what follows is not `:=`.
    std::unique_ptr<ast::Stmt> parseDiscardStmt(bool semicolonOptional);

    // `>>` consumed by the lexer as one Punctuator must be split when it
    // closes nested generic argument lists (e.g. `List<List<int>>`). This
    // helper consumes a single closing `>`, splitting `>>` / `>>=` in place
    // so the leftover stays in `current_` for the outer scope. Returns false
    // when no closing angle is present.
    bool consumeClosingAngle();

    // §1.6 / v0.170 (#1374): uniform-closer keyword label. Call immediately
    // after `consumeKeyword("end")` for a keyword-labelled construct. If the
    // current token is `expected`, it is consumed (label matches); if it is
    // any other keyword from the known end-label set, a mismatch diagnostic
    // is reported and it is consumed for error recovery; otherwise the token
    // is left untouched (bare `end;` form — always valid).
    void consumeOptionalEndKeyword(std::string_view expected);

    // #9958 (§19.2, A.7 ArmBody): a statement-case / catch-arm body that is a
    // STATEMENT ends with the statement's terminating `;`, and the arm
    // separator `,` follows. The statement parsers report a missing `;` at
    // the token that FOLLOWS the statement — for the LAST arm that token is
    // the construct's `end`, so the diagnostic lands a line away from the
    // mistake (MEASURED: the #9958 repro reported 8:5 for a mistake at 7:12,
    // and the author searched the wrong lines). The missing `;` is a mistake
    // AT THE ARM, so the arm reports it, naming the arm-body construct.
    //
    // `armBodyAnchor_` is the arm body's own location; the arm parser sets it
    // (with `armBodyDepth_`) before parsing the body statement, and the first
    // missing-`;` report made by THAT statement consumes it.
    // `stmtDepth_` counts the statement nesting so that a NESTED statement's
    // own missing `;` — the body of an `if`/`while`/`for` arm body — is still
    // reported at that nested statement, not at the arm.
    //
    // `ordinaryMsg` is the caller's ordinary statement-list message for this
    // statement (e.g. "expected ';' after return statement"); it is reported
    // VERBATIM at the token that should have carried the `;`, so that the
    // message text stays greppable in src/.
    void reportMissingStmtSemicolon(std::string_view ordinaryMsg);

    // #9958 (§19.2): is the statement being parsed the ARM BODY itself? The
    // same test reportMissingStmtSemicolon uses — `armBodyDepth_` is the
    // statement depth the arm body is parsed at, so the arm body's OWN
    // statement is at `armBodyDepth_ == stmtDepth_` while a NESTED statement
    // (the body of an `if`/`while`/`for` arm body, or a statement inside the
    // arm body's `do … end` block) is deeper.
    bool inArmBody() const;

    // #9958 (§19.2): the token that ENDS an arm body when the statement's own
    // terminating `;` is missing — the arm separator `,` (§19.2: "The
    // statement's terminating `;` ends the arm body, and the arm separator `,`
    // follows") or the construct's closer. None of them can begin an
    // expression, so a statement that ends there cannot have a value
    // expression.
    bool atArmBodyTerminator() const;

    // #10102 (§19.2, §31.2.2, A.7 ArmBody): does a STATEMENT start at the
    // current token? The test BOTH arm bodies dispatch on — the `case` arm and
    // the catch arm admit the SAME ArmBody forms (§31.2.2: "A catch arm's
    // body uses the same shape as a `case` arm body"), and A.7's Statement
    // alternative is ANY statement, so the dispatch must recognise every
    // statement-leading keyword. A list that misses one sends a legal arm body
    // down the expression path and cascades 30-plus diagnostic lines over the
    // rest of the file (issue #10102).
    bool atArmBodyStatementStart() const;

    // §1.6 / §21.5 (v0.201, #2051): the closer of a `while`/`for`/`await for`.
    // Call after `consumeKeyword("end")`. `keyword` is the loop's introducing
    // keyword (`"while"`/`"for"`); `loopLabel` is its loop label (empty when
    // unlabeled). A loop with a label is a NAMED construct: its closer is the
    // label (`end scan;`) or bare `end;`, and the keyword closer is rejected; an
    // unlabeled loop takes the keyword closer (`end for;`) or bare `end;`, and an
    // identifier closer is rejected. Mismatches report a fix-naming diagnostic
    // and consume the token for error recovery.
    void consumeOptionalLoopEndLabel(std::string_view keyword,
                                     std::string_view loopLabel);

    // Grammar productions.
    std::unique_ptr<ast::ModuleDecl> parseModuleDecl();
    std::unique_ptr<ast::Import> parseImport();
    std::unique_ptr<ast::TopDecl> parseTopDecl();
    std::unique_ptr<ast::TypeDecl> parseTypeOrInterfaceDecl(
        ast::Visibility visibility, std::vector<std::string_view> modifiers);
    std::unique_ptr<ast::TypeAlias> parseTypeAlias();
    // Slice 25.
    std::unique_ptr<ast::TopDecl> parseExtensionDecl(ast::Visibility visibility);
    std::unique_ptr<ast::TopDecl> parseExternBlock();
    std::unique_ptr<ast::Type> parseType();
    // Like parseQualifiedName, but the first component may be a primitive-
    // type keyword (`int`, `string`, `bool`, …). Used only in type position;
    // module and import names go through parseQualifiedName.
    std::unique_ptr<ast::QualifiedName> parseTypeName();
    // Slice 5: generic parameter list `<` (Variance? Identifier) (`,` ...)* `>`.
    // Empty vector if no `<...>` is present at the current position.
    std::vector<ast::GenericParam> parseGenericParams();
    // Slice 5: inheritance clause `:` Type ("," Type)*. `decl` is the
    // enclosing declaration being parsed (kind + name only are used here).
    // For a `Class` decl reaching this function — guaranteed to have NO
    // primary-constructor parameter list, since a primary-ctor class is
    // parsed by the caller's separate `hasPositionalFields` branch — an
    // argument list `(...)` on any inheritance item is rejected with a
    // diagnostic (§11.1 / §22.10 / §12.8, v0.235; issue #2455): the header
    // argument-list shorthand exists to feed a primary constructor's
    // `base(...)` chain, and a class without one gets an implicit
    // no-argument `base()` (§12.8) that cannot receive these arguments.
    // Interface and record decls keep the original tokenize-away behavior
    // unchanged (out of #2455's scope; see the .cpp for the tracking note).
    std::vector<std::unique_ptr<ast::Type>> parseInheritance(
        const ast::TypeDecl* decl);
    // Slice 24: zero or more `where T: Constraint, ...` clauses.
    std::vector<ast::GenericConstraint> parseGenericConstraints();
    // §22.16 (v0.203, #2053): zero or more contract clauses
    // (A.4 `ContractClause ::= "static"? ("requires"|"ensures") Expression ";"`)
    // in the clause region of a method or constructor. Returns whatever
    // clauses were parsed; the marker-wins rule (App. B.2 — `requires`/
    // `ensures` are contextual keywords whose keyword reading always wins
    // in this region) means a `requires`/`ensures` Identifier always opens a
    // clause here, never an expression. The clause region ends at the first
    // non-clause token (the body's `=>` / `;` / statement-starter, or the
    // enclosing scope's continuation for a clause-terminated body-less
    // member).
    std::vector<ast::ContractClause> parseContractClauses();
    // §22.16 (v0.203, #2053): does the token stream at current_ look like the
    // start of a contract clause (`requires` / `ensures`, optionally preceded
    // by `static`)? Used to gate entry into the clause region without
    // committing (so existing zero-clause methods continue to parse exactly
    // as before). Non-const because the two-token lookahead for `static
    // requires|ensures` uses the lazily-populating peekAt buffer.
    bool currentTokenStartsContractClause();
    // Slice 6/10/19/...: a single class member.
    std::unique_ptr<ast::Member> parseMember();
    // §1.4 / Appendix A.4 (v0.361, #10041): does the token at `current_`
    // open a MEMBER (A.4 `Member`)? ONLY a token that cannot occur inside a
    // field's type or initializer answers yes: a Visibility keyword, a
    // member-kind keyword, a member modifier that MODIFIES a member kind
    // (`static method`, `async method`, `static readonly`), and the
    // contextual member keywords with their '(' (`invariant (`, `polymorphic
    // (`). An Identifier followed by ':' does NOT: that shape occurs inside a
    // field's type or initializer all the time (a lambda's parameter
    // `x: int`, a named argument `x: 1`, an object initializer's `x: 1`),
    // and treating it as a member start stopped the recovery in the middle
    // of the failed declaration (#10041's fix-forward).
    bool atMemberStart();
    // §1.4 / Appendix A.4 (v0.361, #10041): skip the rest of a member whose
    // parse failed, stopping at the NEXT member's start (see
    // `atMemberStart`), at the body's `end`, or at the member's own ';'
    // — whichever comes first. The scan tracks the bracket nesting ('(' /
    // '[' / '{') and the nested `end`-terminated constructs ('do' / 'case' /
    // 'try'), so a ';' or an 'end' that belongs to the failed declaration is
    // not mistaken for the end of the declaration or of the body. The
    // skip-to-';' recovery of #10025 ran on into the member that follows a
    // member without a ';' of its own, and that member's own diagnostic was
    // swallowed with it.
    void skipToNextMemberStart(bool interfaceBody = false);
    bool atInterfaceMemberResync(bool noOpenBlock);
    // Slice 34: a single interface member (A.4 InterfaceMember). Smaller and
    // different grammar than class Member — no visibility, signature only.
    std::unique_ptr<ast::Member> parseInterfaceMember();
    // Caller has already consumed the `method` keyword.
    // #783: `memberStart` is the location of the member's first token (so the
    // builder can slice the full method-declaration text for cross-module
    // generic-method body export); the span is stamped here because only this
    // function knows where the body terminates.
    std::unique_ptr<ast::MethodDecl> parseMethodDeclBody(
        ast::Visibility visibility, std::vector<std::string_view> modifiers,
        SourceLocation memberStart = {});
    // Caller has already consumed `method operator`.
    // fix #2418: `memberStart` (default {} for call sites with none to give,
    // e.g. none today) anchors OperatorDecl::span.begin, mirroring
    // parseMethodDeclBody's #783 convention, so SymbolCollection's
    // MethodSymbol::declLoc (operators reuse MethodSymbol) has a real
    // location to read instead of the default {0,0}.
    std::unique_ptr<ast::Member> parseOperatorDeclBody(
        ast::Visibility visibility, std::vector<std::string_view> modifiers,
        SourceLocation memberStart = {});
    std::vector<ast::Param> parseParamList();
    // Slice 41: A.3 PositionalField list — `Identifier ":" Type
    // SerializedClause?`. Distinct from ParamList: no modifiers, no default
    // value, but admits a SerializedClause per field.
    std::vector<ast::Param> parsePositionalFieldList();
    // §A.3 / §35.1 (v0.200, #2044): `CaseField ::= "owned"? Identifier ":"
    // Type SerializedClause?` — PositionalField plus the optional leading
    // `owned` marker (stored in `Param::modifier`).
    std::vector<ast::Param> parseCasePayloadList();
    // Slice 49: A.4 ArgList — `Argument ("," Argument)*`. Caller is
    // positioned at the first token of the first argument; the closing `)`
    // is left for the caller to consume.
    // `isIndexPosition` (default false) suppresses the bare `owned` rejection,
    // letting index arguments through to sema's checkIndexArgsPositional (which
    // fires with §23.5); at call positions the parser keeps rejecting `owned`
    // with §A.4 per proposal 0090 / v0.246.
    std::vector<ast::CallArgument> parseArgList(bool isIndexPosition = false);
    // Slice 36: a single LambdaParam (A.7). Differs from method ParamList
    // in that the `: Type` ascription is optional.
    ast::Param parseLambdaParam();
    // §27.4 (v0.183, #1408) / A.7 `LambdaDestructure ::= QualifiedName "("
    // LambdaSlot ("," LambdaSlot)* ")"`. Caller (parseLambdaParam) has
    // confirmed via tokensLookLikeLambdaDestructure() that the parser is
    // positioned at the QualifiedName head. Reuses parsePositionalPattern
    // for slot parsing (same spelling as §19.3 case-pattern destructuring),
    // then validates every slot — recursively, through nested destructuring —
    // is one of the three irrefutable forms A.7 admits (naked binding, `_`,
    // nested LambdaDestructure), reporting a dedicated diagnostic for any
    // other pattern shape (constant/range/relational/type-test/`var`-form/
    // alternative — all refutable, and a parameter list is not a `case`).
    std::unique_ptr<ast::DestructuringPattern> parseLambdaDestructure();
    void validateLambdaDestructureSlots(const ast::DestructuringPattern& dp);
    // Lookahead: does the token stream starting at current_ look like a
    // LambdaDestructure head — `QualifiedName "("`? Used to discriminate the
    // two LambdaParam alternatives before committing to either parse path.
    bool tokensLookLikeLambdaDestructure();
    // Slice 37: peek-style helper — is the parser positioned at the start
    // of a `get`/`set` accessor (with optional Visibility prefix)?
    bool isPropertyAccessorStart();
    // Slice 37: parse one Accessor within a PropertyBody block form.
    ast::PropertyAccessor parsePropertyAccessor();
    // fix #10090 (§23.3, Appendix A.4, v0.361): resynchronise after a
    // MALFORMED accessor body (neither `=> …` nor `;`): the accessor's own
    // ';' ends the accessor (A.4 AccessorBody is ';'-terminated); the
    // ENCLOSING scope's 'end' and the next member's start are left for
    // their owners.
    void skipMalformedAccessorBody();
    // fix #10090 (§23.3, Appendix A.4, v0.361): close a property's accessor
    // block whose accessor body was malformed. The ONE report at the
    // malformed body is the whole report for the property, so the property's
    // own 'end'/';' are NOT reported as missing; the block's 'end' is
    // consumed only when it is THIS property's (A.4's block form is
    // `Accessor* "end" Identifier? ";"` and the Identifier matches the
    // property's own name) — an 'end' that belongs to the ENCLOSING scope
    // is left for it, so the enclosing scope still closes on it.
    // Returns true when the block's 'end' was consumed.
    bool closePropertyAccessorBlockAfterMalformedAccessor(
        ast::PropertyDecl* pd);
    // fix #10091 (§22.7 / Appendix A.4, v0.361): close a constructor whose
    // parameter list was malformed. The ONE report at the malformed
    // parameter list is the whole report for the constructor, so the
    // constructor's own 'end'/';' are NOT reported as missing; the 'end' is
    // consumed only when it is THIS constructor's (A.4's form is
    // `Statement* "end" "constructor"? ";"`, plus the author's own
    // constructor name — the name A.4 has no slot for) — an 'end' that
    // belongs to the ENCLOSING scope is left for it, so the enclosing scope
    // still closes on it. ctorName is the author's name, empty when the
    // constructor's header carried none.
    void closeConstructorAfterMalformedParamList(std::string_view ctorName);
    // Slice 38: patterns and case expressions (§A.7).
    // parsePattern parses an AltPattern (§A.7, v0.167 #1371): a primary
    // pattern optionally followed by `|`-joined constant alternatives.
    // parsePrimaryPattern parses one non-alternative pattern. inPositional is
    // threaded through so a naked-binding Identifier can be recognized in a
    // destructuring slot.
    std::unique_ptr<ast::Pattern> parsePattern(bool inPositional = false);
    std::unique_ptr<ast::Pattern> parsePrimaryPattern(bool inPositional = false);
    // §19.3 / §A.7 (v0.167, #1371): fold one already-parsed primary pattern
    // into an alternatives ConstantPattern as a constant member, rejecting a
    // structurally non-constant member with the §19.3 membership diagnostic.
    void appendAlternativeMember(ast::ConstantPattern& cp,
                                 std::unique_ptr<ast::Pattern> p);
    // parseCaseArm: when `scrutineeLess` is true the arm "pattern" is a
    // full boolean expression (§19.1 scrutinee-less form); the Pattern
    // grammar is bypassed and parseExpression() is used directly, wrapping
    // the result in a ConstantPattern so the arm's pattern field is always
    // non-null. Issue #657 / spec_0026, spec_0020, spec_0100.
    ast::CaseArm parseCaseArm(bool scrutineeLess = false);
    // #9953: the arm parser for the RETIRED `end`-closed `case`/`when`
    // expression spellings (v0.208 / v0.289). Those spellings are rejected
    // with one targeted diagnostic, and the old form is then parsed for
    // recovery — so the recovery must consume the construct's WHOLE extent,
    // or every token after it is re-read as the enclosing construct's body and
    // ONE cause becomes a cascade (MEASURED: 47 diagnostics for one nested
    // statement-position `case`). The retired spelling covers the
    // statement-position case as well, and THAT case's arms carry statement
    // bodies (a `do … end` block or a single statement — §19.2 / A.7 ArmBody),
    // which the expression-position arm parser cannot read. So the recovery
    // uses the statement-position arm parser; the live `(case … of …)` atom
    // keeps the expression-position one, whose arms are expression-bodied
    // only (§19.2).
    ast::CaseArm parseRetiredCaseArm(bool scrutineeLess = false);
    // #744 / §19: `case` always takes a scrutinee (the scrutinee-less form is
    // now `when`); no source-line heuristic is consulted.
    // §19.1/§19.7 (v0.208, #2079): the expression form is the parenthesized
    // ATOM `(case … of arm, …)` — `parenAtom` true means the caller consumed
    // the opening `(` and the closer is `)`; false means the RETIRED bare
    // `case … end` expression spelling reached expression position — the
    // targeted migration diagnostic is reported and the old form is parsed
    // for recovery.
    std::unique_ptr<ast::Expr> parseCaseExpr(bool parenAtom);
    // §19.1 / A.7 CaseExpr (v0.166, #1370): consume the `of` delimiter that
    // terminates the case scrutinee, reporting the missing-`of` diagnostic
    // otherwise. `of` is a CONTEXTUAL keyword — it is not in Appendix B's
    // reserved-word list, so it is lexed as an ordinary identifier and
    // recognized only in this position; identifiers named `of` elsewhere are
    // unaffected. Returns true when the delimiter was present.
    bool expectOfDelimiter();
    // v0.289 (§19, §22.4, Appendix A.6/A.7, proposal 0122 L1): the `when`-led
    // expression is retired. Calls parseWhenExpr which reports the error and
    // continues parsing for recovery.
    std::unique_ptr<ast::Expr> parseWhenExpr(bool parenAtom);
    // §20 / A.7 IfExpr (v0.208, #2079): the conditional atom
    // `(if c then a elif c2 then b else d)`. The caller consumed the opening
    // `(` and current_ is the `if` keyword — the reading is committed ("("
    // followed by reserved `if` begins no other expression). Produces the
    // (right-nested, for elif chains) ConditionalExpr representation the
    // retired postfix spelling produced, so sema/ownership/codegen are
    // unchanged (v0.208: semantics untouched).
    std::unique_ptr<ast::Expr> parseIfExprAtom();
    // §17.15 / A.7 BindExpr (v0.216, #2098): the binding atom
    // `(var x := E; var y := E2; body)`. The caller consumed the opening `(`
    // and current_ is the reserved `var` — which begins no other expression,
    // so the reading is committed at the second token like the other paren
    // atoms. Clauses `var x (":" Type)? ":=" Expr ";"` chain while the next
    // token is `var` (at least one is guaranteed by the dispatch); the body
    // is one full Expression; the atom supplies its own `)`. Clause
    // initializers admit the `owned` binding-position transfer marker
    // (K3.4, §28.3); the body position does not (§17.15).
    std::unique_ptr<ast::Expr> parseBindExprAtom();
    // §20 (v0.208, #2079): retired-postfix-conditional diagnostic — the
    // sibling of checkRetiredParenLambda for `x if c else y`. Called at the
    // same generic-error sites; when the unexpected token is `if` and an
    // error-path scan finds a top-level `else` before `then`/`do`/`;`, the
    // targeted migration diagnostic is reported and the `if c else y` tail
    // is swallowed. Returns true when it fired.
    bool checkRetiredPostfixConditional();
    // Umbrella for the v0.208/v0.217 retired-spelling checks at statement/
    // argument error sites.
    bool checkRetiredExprSpelling();
    // The positional sub-pattern of `Name(p1, p2)` destructuring. Mostly
    // delegates to parsePattern, but also admits naked-binding Identifier
    // per A.7.
    ast::PositionalPattern parsePositionalPattern();
    // `qualifiedNameToExpr` rebuilds a QualifiedName as the corresponding
    // Identifier/MemberAccess expression chain (used to fold a NamedPattern
    // into a ConstantPattern alternative member).
    std::unique_ptr<ast::Expr> qualifiedNameToExpr(
        std::unique_ptr<ast::QualifiedName> qn);
    // Slice 39: statement-position `case` (A.6). Sibling of parseCaseExpr;
    // arms have Expression-form, Statement-form, or `do … end` bodies.
    std::unique_ptr<ast::Stmt> parseCaseStmt();
    ast::CaseArm parseCaseStmtArm(bool scrutineeLess = false);
    // #10077 (§19.2, A.7 ArmBody): parse an arm body that is a STATEMENT
    // (a `case` arm's or a catch arm's Statement-form body), with the ARM's
    // anchor in place — and GIVE THE ANCHOR BACK afterwards.
    //
    // The anchor is the arm body's own location: the arm body's own missing
    // `;` is reported THERE (see reportMissingStmtSemicolon). It is saved and
    // RESTORED around the body statement, because a NESTED arm parse inside
    // that statement sets the anchor for ITSELF and would otherwise take the
    // OUTER arm's anchor with it: the outer arm body's own missing `;` would
    // then fall back to the ORDINARY location — the token after the
    // statement, i.e. the construct's `end` — instead of AT THE ARM
    // (MEASURED on the base: the #10077 repro reported 11:5 for a mistake at
    // 6:12; the same mistake in the UN-NESTED shape is reported at the arm).
    std::unique_ptr<ast::Stmt> parseArmBodyStatement();
    // Slice 41: parse `serialized ( "skip" | StringLiteral? "optional"? )`
    // (A.4 SerializedClause). The caller checks `isSerializedClauseStart()`
    // first — `serialized` is contextual so we identify by text.
    bool isSerializedClauseStart() const;
    std::unique_ptr<ast::SerializedClause> parseSerializedClause();
    // §9.2 / fix #4643: parse `equality skip` (A.4 EqualityClause). The
    // caller checks `isEqualityClauseStart()` first — `equality` is
    // contextual (App. B.2) so we identify by text. Only the `skip` form
    // exists (no name, no `optional`); the parser rejects other forms
    // (§9.2 line 1385 — vocabulary is one word, closed).
    bool isEqualityClauseStart() const;
    std::unique_ptr<ast::EqualityClause> parseEqualityClause();
    // §9.8 v0.141 (P6): class-body `polymorphic("disc": Type, ...);` member
    // clause — populates decl.serializedClass->polyCases.
    void parsePolymorphicMember(ast::TypeDecl& decl);
    // fix #4222 (§26.3, Appendix A.4, v0.298): `parseExtensionDecl`'s member
    // loop's own variant — an extension body has no `TypeDecl` for
    // `parsePolymorphicMember` to mutate (`decl.serializedClass`), so a
    // `polymorphic(...)` clause inside an extension is parsed-and-discarded
    // here instead, emitting exactly ONE §26.3-citing diagnostic rather than
    // falling through to `parseMember()`'s generic member-kind dispatch
    // (which has no arm for a bare `polymorphic` identifier and previously
    // cascaded one "expected member visibility ... or member-kind keyword"
    // diagnostic per stray token — measured: 7 for one clause).
    void parseAndDiscardExtensionPolymorphicMember();
    // §27.3 / A.7 (v0.217, #2101): retired-lambda-spelling diagnostics. The
    // keyword-led form needs NO lookahead (the pre-v0.217
    // `tokensLookLikeLambda` scan-to-`)` — the parser's one unbounded
    // buffered lookahead — is deleted with the old spelling); these helpers
    // exist purely to turn the parse errors an old-spelling `(params) =>
    // body` now produces into one targeted "insert `lambda`" diagnostic.
    //
    // checkRetiredParenLambda: called at generic-error sites (a missing `;`
    // after a statement, a missing `,`/`)` after a call argument) — if the
    // unexpected token is `=>`, report the targeted diagnostic, swallow the
    // arrow and the lambda body, and return true (the caller then skips its
    // generic error). Never called from arm/guard contexts, where an
    // expression legitimately precedes `=>`.
    bool checkRetiredParenLambda();
    // retiredLambdaHeadAhead: ERROR-PATH-ONLY scan — from inside an already-
    // failed parenthesized expression, peek to the matching `)` and test for
    // `=>`. Runs only when the paren-expression parse has already failed at
    // `,`/`:` (a multi-param or type-ascribed retired head), so it is a
    // diagnostic-quality aid, not a dispatch lookahead.
    bool retiredLambdaHeadAhead();
    // skipRetiredLambdaBody: consume and discard the body after a retired
    // `=>` (an expression, or `do … end`), so one old lambda yields one
    // diagnostic instead of a cascade.
    void skipRetiredLambdaBody();
    // per §22.12 (v0.343): the generics-vs-less-than resolution, in ONE
    // place.  Disambiguates a generic-argument list (`Id<T>(…)`,
    // `Registry<T>.Make(…)`, `Tree<T>.Node<U>.Create()`) from a relational
    // comparison chain (`expr < T > expr`).  peekAt(0) is the `<` token.
    //
    // The rule is PURELY SYNTACTIC and its successor set is NORMATIVE: the
    // closing `>` must be immediately followed by a token that can continue a
    // primary expression — `.`, `?.`, `(`, `[` — or by a token that cannot
    // begin an operand — `)`, `]`, `,`, `;`.  That set is spelled out once,
    // in `genericArgsCloserFollows` (Parser_Exprs.cpp), and this ONE scan
    // applies it; every commit point consults this scan, so the set cannot
    // drift per site again.
    //
    // Returns `None` when the `<` is the relational operator, `Dot` when the
    // closing `>` is followed by `.` (the type arguments belong to a type),
    // `Other` when it is followed by one of the other seven successors (the
    // type arguments belong to a method).  Uses bounded lookahead; bails out
    // on EOF or on tokens that cannot appear inside a type-argument list.
    GenericArgsCloser tokensLookLikeGenericArgs();
    // Slice 11: a single statement. Dispatches on the first token: `var` /
    // `using` for LocalDecl, `return` for ReturnStmt, otherwise an
    // expression that may be the start of an AssignmentStmt or an
    // ExpressionStmt.
    std::unique_ptr<ast::Stmt> parseStatement();
    std::unique_ptr<ast::Stmt> parseStatementImpl();
    // #10144 (§21.10, A.6, v0.361): a LOCAL TYPE DECLARATION in an
    // EXPRESSION position. current_ is the `record` / `enum` keyword. The
    // declaration is rejected ONCE, AT that keyword, and then SKIPPED whole,
    // so the enclosing construct's own tokens are read as themselves and the
    // rest of the file parses cleanly. Returns null (the position admits no
    // expression).
    std::unique_ptr<ast::Expr> rejectLocalTypeDeclInExpressionPosition();
    // #10164 (§21.10, A.6, v0.361): the `;` that the #10144 recovery
    // consumed as the RECORD SHORTHAND's own terminator may be the
    // ENCLOSING STATEMENT's terminator as well — the issue's shape,
    // `var z := record R(x: int);`, is ONE `;` with TWO claimants.
    //
    // `notePendingStmtSemicolon` records that a `;` was consumed as the
    // declaration's and WHERE the token after it is; `takePendingStmtSemicolon`
    // is the STATEMENT's side of it: a statement whose own terminator check
    // lands exactly on that token has already been given its `;`, so it
    // reports nothing (the recovery's ONE diagnostic stands alone).
    void notePendingStmtSemicolon(const SourceLocation& after);
    bool takePendingStmtSemicolon();
    // Slice 7: primary expressions plus postfix `.member` and `(args)`.
    // Slice 8: precedence-climbing binary expressions wrap primary+postfix.
    // Slice 9: unary prefix sits between binary and postfix.
    std::unique_ptr<ast::Expr> parseExpression();
    std::unique_ptr<ast::Expr> parseExpressionImpl();
    std::unique_ptr<ast::Expr> parseBinaryExpression(int minPrecedence);
    std::unique_ptr<ast::Expr> parseUnaryExpression();
    std::unique_ptr<ast::Expr> parsePrimaryExpression();
    std::unique_ptr<ast::Expr> parsePrimaryExpressionImpl();
    std::unique_ptr<ast::Expr> parsePostfix(std::unique_ptr<ast::Expr> head);
    std::unique_ptr<ast::QualifiedName> parseQualifiedName();
    // §18.5: split an interpolated string token into alternating literal
    // and expression parts. Fills `e.parts` in place.
    void splitInterpolation(ast::InterpolatedStringExpr& e);

    // Bounded guard on expression-recursion depth (fix #4348). A
    // parenthesized sub-expression recurses through `parseExpression()` from
    // `parsePrimaryExpressionImpl()`'s `(` arm — without a depth bound,
    // deeply nested but valid source overflows the native call stack and
    // SIGSEGVs the compiler. Each `parseExpressionImpl()` entry bumps this
    // counter and bails with a located diagnostic once it exceeds the cap
    // (no real Bezel program gets anywhere near it). Reset at the start of
    // `parseCompilationUnit()` so a parse run starts clean.
    static constexpr std::size_t kMaxExpressionRecursion = 1000;
    std::size_t expressionRecursionDepth_ = 0;

    Lexer& lexer_;
    DiagnosticEngine& diagnostics_;
    Token current_{};
    std::deque<Token> peeked_; // see peekAt()
    // #9958 (§19.2, A.7 ArmBody): the ARM-BODY anchor for a statement's
    // missing terminating `;` — see reportMissingStmtSemicolon.
    // `armBodyAnchor_` is the arm body's own location; the arm parser sets it
    // (with `armBodyDepth_`) before parsing the body statement, and the first
    // missing-`;` report made by THAT statement consumes it.
    // `stmtDepth_` counts statement nesting so that a NESTED statement's own
    // missing `;` — the body of an `if`/`while`/`for` arm body — is still
    // reported at that nested statement, not at the arm.
    SourceLocation armBodyAnchor_;
    int armBodyDepth_ = -1;
    int stmtDepth_ = 0;
    // #10164 (§21.10, A.6, v0.361): the `;` the #10144 recovery consumed as
    // the RECORD SHORTHAND's own terminator, and the token AFTER it — the
    // statement's own terminator check may claim that `;` (see
    // takePendingStmtSemicolon). The flag is cleared at the start of every
    // statement, so only the statement the declaration was written in can
    // claim it.
    bool pendingStmtSemicolon_ = false;
    SourceLocation pendingStmtSemicolonAfter_;
    // Slice 50: when true, the postfix `with` suffix (record copy-with /
    // object initializer block) is *not* consumed by parsePostfix. Used to
    // parse the iterable expression of an `await for` so its trailing
    // `with EXPR` cancellation-token clause (§30.7) stays available to the
    // for-statement parser.
    bool disableWithSuffix_ = false;
    // Slice 58 / fix #4661 (§32.8, v0.313): when true, `env` is accepted as
    // a bare marker in parameter lists. The `env` marker is valid ONLY inside
    // an extern declaration's parameter list and the function types within it.
    // Set only while parsing an extern block's parameter list.
    bool parsingExternParamList_ = false;
    // §1.4 / Appendix B.1 (v0.361): the reserved words the declaration being
    // parsed reported as a NAME (a parameter name, a lambda parameter name).
    // A use of one of them in expression position reads the name that
    // declaration introduced, so one reserved-word declaration yields ONE
    // diagnostic instead of a cascade of "expected expression" at every use in
    // the body (issue #9955). Only the words a slot's own MODIFIER branch can
    // swallow are recorded (see `reportReservedWordBindingName`), and the set
    // is emptied when the next declaration starts.
    std::vector<std::string_view> reservedWordNames_;
    // §1.4 / Appendix A.4 (v0.361, #10041): set when the last member parse
    // failed AND its recovery already resynchronised the token stream at the
    // next member's start (or at the body's `end`). The member loop must NOT
    // step over that boundary — stepping over it swallows the next member's
    // own diagnostic (issue #10041). Reset at the start of every member
    // parse, so it always describes the LAST parse.
    bool memberResynced_ = false;
    // (The pre-v0.217 `suppressTopLevelLambda_` when-guard carve (#1256) is
    // deleted: a keyword-led lambda (§27.3, v0.217) commits at `lambda`, so
    // a parenthesized guard followed by the arm `=>` can never be mis-read
    // as a lambda head.)
};

} // namespace bezel
