#include "parser/Parser.hpp"
#include "parser/Parser_impl.hpp"

#include "lexer/Lexer.hpp" // charLiteralEnd — §18.5's nested-literal skip

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace bezel {

namespace {

// Best-effort recognizer for the §18.5 hole-delimitation sharp edge (#2102):
// an unparenthesized generic-argument list at the top level of a hole —
// `Identifier<T1, T2>.Member` / `Identifier<T1, T2>(args)`, the Appendix A.7
// `Identifier GenericArgs` atom, disambiguated the same way §14.1/§22.12
// disambiguate it everywhere else it appears (`Parser::tokensLookLikeGenericArgs`:
// a bare `<` right after a name,
// followed only by TypeArgToken-shaped tokens, closing on a bare `>`/`>>`
// immediately followed by one of §22.12's eight successors
// (`genericArgsCloserFollows` in Parser_impl.hpp) — has its top-level comma or
// colon cut by the normative hole-delimitation rule (§18.5, v0.172, #1339). That rule's
// tracked nesting set is `()[]{}` only and does not extend to `<...>`: this is
// the CURRENT spec text, read literally, and is not changed here (`<` doubles
// as the relational/`<>`/`<<` operator family, and generic-vs-relational is
// only resolvable with this same lookahead — seeing this as a plain
// character-nesting rule like the others is exactly the tension #2102 records
// and defers to a spec ruling). So this recognizer does NOT change which
// programs compile — the cut, and the resulting error, remain exactly today's
// spec-conformant behavior. It exists purely so a clear, on-point diagnostic
// can be raised at the cut, instead of leaving a confusingly-unrelated
// downstream type error (e.g. "operator '<' is not defined for type ...") to
// describe the mistake alone.
//
// Re-lexes `exprText` with a throwaway Lexer/DiagnosticEngine (discarded —
// this is advisory only and must never influence real diagnostics or the
// actual split) and reports whether `cutOffset` (the byte offset, within
// exprText, of the `,`/`:` the real rule cut on) falls strictly inside a
// confirmed generic-argument-list's token span.
bool holeCutInsideGenericArgList(std::string_view exprText,
                                  std::size_t cutOffset) {
    DiagnosticEngine scratchDiag;
    Lexer lex(exprText, scratchDiag);
    std::vector<Token> toks;
    for (;;) {
        Token t = lex.next();
        bool atEnd = t.kind == TokenKind::EndOfFile;
        toks.push_back(t);
        if (atEnd) break;
    }
    auto isName = [](const Token& t) {
        return t.kind == TokenKind::Identifier ||
               (t.kind == TokenKind::Keyword && isPrimitiveTypeKeyword(t.text));
    };
    auto isTypeArgToken = [](const Token& t) {
        if (t.kind == TokenKind::Identifier) return true;
        if (t.kind == TokenKind::Keyword) return isPrimitiveTypeKeyword(t.text);
        if (t.kind == TokenKind::Punctuator)
            return t.text == "," || t.text == "?" ||
                   t.text == "[" || t.text == "]";
        return false;
    };
    for (std::size_t i = 1; i + 1 < toks.size(); ++i) {
        const Token& open = toks[i];
        if (open.kind != TokenKind::Punctuator || open.text != "<") continue;
        if (!isName(toks[i - 1])) continue;  // §A.7: needs an `Identifier` receiver

        std::size_t depth = 1;
        std::size_t j = i + 1;
        bool closed = false;
        for (; j < toks.size(); ++j) {
            const Token& u = toks[j];
            if (u.kind == TokenKind::EndOfFile) break;
            if (u.kind == TokenKind::Punctuator && u.text == "<") {
                ++depth;
                continue;
            }
            if (u.kind == TokenKind::Punctuator && u.text == ">>") {
                // Mirrors tokensLookLikeGenericArgs: `>>` closes two
                // levels at once; closing exactly the outstanding two is a
                // match, closing just one (depth==1) is malformed (bail).
                if (depth <= 2) {
                    if (depth == 2) closed = true;
                    break;
                }
                depth -= 2;
                continue;
            }
            if (u.kind == TokenKind::Punctuator && u.text == ">") {
                if (--depth == 0) { closed = true; break; }
                continue;
            }
            if (!isTypeArgToken(u)) break;  // not a type-arg list after all
        }
        if (!closed) continue;
        // The §18.5 (v0.226, #2139) case: a bare `Identifier<T1, T2>` at the
        // hole's top level — the `>` is the LAST token of the fragment (no
        // `.Member` / `(...)` access follows). The cut on `,` still happened
        // mid-generic-args; the §18.5 rule applies, and the fragment now
        // contains an unmatched `<`. Without this branch, the recognizer
        // would reject the case and the user would see a confusing downstream
        // type error ("operator `<` is not defined", "unresolved identifier
        // `x`", etc.) pointing at the wrong construct. (A relational chain
        // like `a < b, c > d` keeps a non-EOF token after the `>` and so
        // still falls through to the `followedByAccess` check.)
        const std::size_t afterIdx = j + 1;
        const bool afterIsEof = afterIdx >= toks.size() ||
            toks[afterIdx].kind == TokenKind::EndOfFile;
        if (afterIsEof) {
            if (cutOffset > open.location.offset &&
                cutOffset < toks[j].location.offset + toks[j].text.size())
                return true;
            continue;
        }
        const Token& after = toks[afterIdx];
        // The same test the parser's commit points make (§22.12, v0.343): the
        // closing `>` of a generic-argument list is followed by one of the
        // eight successors.  fix #7163: this used to accept only `.` and `(`,
        // a third partial copy of the set.
        if (!genericArgsCloserFollows(after)) continue;

        std::size_t spanStart = open.location.offset;
        std::size_t spanEnd = toks[j].location.offset + toks[j].text.size();
        if (cutOffset > spanStart && cutOffset < spanEnd) return true;
    }
    return false;
}

// §18.5 (v0.306, #4517): compute the SourceLocation of `text[uptoOffset]`
// given that `text[0]` sits at `base` in the enclosing file. A hole's
// expression text is re-lexed from a standalone copy (see splitInterpolation
// below), so its own Lexer's locations start fresh at {1, 1, 0} unless
// rebased — before this, a diagnostic anywhere inside a hole (e.g. "expected
// expression" on `{if cmp < 0 then ... }` missing its mandatory outer parens)
// printed as the file's `1:1` instead of pointing at the hole. Mirrors
// Lexer::locationAt's walk (CR/CRLF/LF each advance the line once and reset
// the column; every other byte advances the column), just parameterized over
// an arbitrary starting location instead of always the file origin.
SourceLocation advanceLocation(SourceLocation base, std::string_view text,
                                std::size_t uptoOffset) {
    std::uint32_t line = base.line;
    std::uint32_t column = base.column;
    const std::size_t limit = uptoOffset < text.size() ? uptoOffset : text.size();
    for (std::size_t i = 0; i < limit; ++i) {
        char c = text[i];
        if (c == '\r') {
            ++line;
            column = 1;
            if (i + 1 < limit && text[i + 1] == '\n') ++i; // CRLF is one line break
        } else if (c == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
    }
    return SourceLocation{line, column,
                          static_cast<std::uint32_t>(base.offset + uptoOffset)};
}

} // namespace

Parser::Parser(Lexer& lexer, DiagnosticEngine& diagnostics)
    : lexer_(lexer), diagnostics_(diagnostics) {
    advance(); // prime current_ with the first token
}

// §18.5 / §18.7: split an interpolated string token into its alternating
// literal and expression parts.  The lexer has already validated balanced
// braces, so we can walk the content in a single pass:
//  - literal chars accumulate into `current_literal`
//  - `{` opens an expression region; we find the matching `}` and create a
//    sub-parser to parse one expression from that slice
//  - `{{` / `}}` are literal-brace escapes; verbatim strings skip all `\`
//  - `\` in non-verbatim strings is consumed as an escape sequence
void Parser::splitInterpolation(ast::InterpolatedStringExpr& e) {
    std::string_view raw = e.text;   // full `$"..."` or `$@"..."` token text
    // Determine where the content starts and ends.
    size_t start = e.isVerbatim ? 3 : 2;  // skip `$@"` or `$"`
    if (raw.size() < start + 1) return;
    size_t end = raw.size() - 1;          // before the closing `"`

    std::string literal;
    size_t i = start;
    while (i < end) {
        char c = raw[i];
        // Literal-brace escapes `{{` → `{` and `}}` → `}`.
        if (c == '{' && i + 1 < end && raw[i + 1] == '{') {
            literal.push_back('{');
            i += 2;
            continue;
        }
        if (c == '}' && i + 1 < end && raw[i + 1] == '}') {
            literal.push_back('}');
            i += 2;
            continue;
        }
        // Expression region `{expr}`.
        if (c == '{') {
            ++i; // past `{`
            // Find matching `}` tracking brace depth (and nested strings).
            size_t exprStart = i;
            int depth = 1;
            // per §18.5 (v0.334): the format spec runs from the FIRST
            // top-level `:` to the hole's closing `}`, so only the text
            // before that `:` is hole-expression source. This scan must
            // agree with `Lexer::scanInterpolatedString`, which cut the
            // token the same way — a disagreement here would show up as a
            // hole whose text the lexer and the parser disagree about.
            bool inFormatSpec = false;
            while (i < end && depth > 0) {
                char ic = raw[i];
                if (ic == '"') {
                    // Nested string — skip to its closing `"`.
                    ++i;
                    while (i < end && raw[i] != '"') {
                        if (!e.isVerbatim && raw[i] == '\\') ++i; // escape
                        ++i;
                    }
                    if (i < end) ++i; // closing `"`
                } else if (!inFormatSpec && depth == 1 && ic == '\'') {
                    // per §18.5 (v0.334): a nested char literal is one opaque
                    // unit; its `}` must not be taken for the hole's closer.
                    // `charLiteralEnd` reports a COMPLETE literal, so an
                    // apostrophe that never closes (`HH'` in `{d:HH'}`) stays
                    // content and the hole's `}` closes it as before.
                    const size_t litEnd = charLiteralEnd(raw, i);
                    if (litEnd != std::string_view::npos && litEnd <= end)
                        i = litEnd;
                    else
                        ++i;
                } else if (ic == ':' && depth == 1) { inFormatSpec = true; ++i; }
                else if (ic == '{') { ++depth; ++i; }
                else if (ic == '}') { --depth; if (depth > 0) ++i; else break; }
                else ++i;
            }
            // `raw[exprStart..i)` is the expression text.
            std::string_view exprText = raw.substr(exprStart, i - exprStart);
            if (i < end) ++i; // consume `}`

            // Flush any accumulated literal.
            if (!literal.empty()) {
                ast::InterpPart lp;
                lp.literal = std::move(literal);
                e.parts.push_back(std::move(lp));
                literal.clear();
            }
            // Sub-parse the expression, delimiting the alignment `,` and the
            // format-spec `:` per the normative §18.5 hole-delimitation rule
            // (v0.172, #1339): both are recognized ONLY at the hole's top
            // nesting level. The scan tracks `()` `[]` `{}` depth and skips
            // nested string/char literals (their `,`/`:`/braces do not
            // delimit). The FIRST top-level `,` begins the alignment; the
            // FIRST top-level `:` begins the format spec (Bezel has no other
            // top-level colon meaning inside a hole expression, so no
            // heuristic is needed — the earlier "looks like a format" guard is
            // gone). The format spec runs to the hole's closing `}` and is
            // brace-free (a `{` in it is a compile error). The spec is stored in
            // InterpPart::formatSpec (encoded as [","WIDTH][":"FORMAT]) and
            // applied at codegen time (avoids a dangling-string_view bug from
            // rewriting the expression text).
            std::string_view actualExpr = exprText;
            std::string fmtSpec;
            {
                int d = 0; // paren/bracket/brace depth
                std::size_t cutOffset = std::string_view::npos;
                char cutChar = '\0';
                for (size_t k = 0; k < exprText.size(); ++k) {
                    char ek = exprText[k];
                    // Skip a nested string literal as a unit.
                    if (ek == '"') {
                        ++k;
                        while (k < exprText.size() && exprText[k] != '"') {
                            if (!e.isVerbatim && exprText[k] == '\\' &&
                                k + 1 < exprText.size())
                                ++k;
                            ++k;
                        }
                        continue;
                    }
                    // Skip a nested char literal as a unit.
                    if (ek == '\'') {
                        ++k;
                        while (k < exprText.size() && exprText[k] != '\'') {
                            if (exprText[k] == '\\' && k + 1 < exprText.size()) ++k;
                            ++k;
                        }
                        continue;
                    }
                    if (ek == '(' || ek == '[' || ek == '{') { ++d; continue; }
                    if (ek == ')' || ek == ']' || ek == '}') { --d; continue; }
                    if (d != 0) continue;
                    // Top-level `:` begins the format spec (everything after it).
                    if (ek == ':') {
                        actualExpr = exprText.substr(0, k);
                        fmtSpec = std::string(exprText.substr(k + 1));
                        cutOffset = k;
                        cutChar = ':';
                        break;
                    }
                    // Top-level `,` begins the alignment; `,WIDTH[:FORMAT]`.
                    if (ek == ',') {
                        actualExpr = exprText.substr(0, k);
                        fmtSpec = "," + std::string(exprText.substr(k + 1));
                        cutOffset = k;
                        cutChar = ',';
                        break;
                    }
                }
                // §18.5 (v0.172, #1339) sharp edge (#2102): the hole-delimitation
                // rule's tracked nesting set is `()[]{}` only, so a top-level
                // `,`/`:` inside an unparenthesized generic-argument list
                // (`Identifier<T1, T2>.Member` / `(...)`) is still cut here —
                // that acceptance behavior is unchanged. When it is, name the
                // actual construct instead of leaving a downstream, unrelated
                // type error (e.g. an `operator '<' is not defined` on the
                // truncated fragment) to describe the mistake alone.
                if (cutOffset != std::string_view::npos &&
                    holeCutInsideGenericArgList(exprText, cutOffset)) {
                    diagnostics_.report(
                        Severity::Error, e.span.begin,
                        std::string("interpolation hole's `") + cutChar +
                        "` falls inside what looks like an unparenthesized "
                        "generic-argument list (`Identifier<...>`) rather than "
                        "starting the alignment/format spec — \xC2\xA7"
                        "18.5's hole-delimitation rule nests `()[]{}` only, not "
                        "`<...>`; parenthesize the expression, e.g. "
                        "`{(Expr<T1, T2>.Member)}`, so the whole call sits "
                        "inside the hole's top nesting level (\xC2\xA7"
                        "18.5, v0.172, #1339)");
                }
                // §18.5 (v0.172, #1339): the format spec is brace-free — a `{`
                // in it is a compile error. Check the FORMAT portion (after any
                // `,`WIDTH alignment prefix).
                std::string_view fmtPortion = fmtSpec;
                if (!fmtPortion.empty() && fmtPortion.front() == ',') {
                    size_t colon = fmtPortion.find(':');
                    fmtPortion = (colon == std::string_view::npos)
                        ? std::string_view()
                        : fmtPortion.substr(colon + 1);
                }
                if (fmtPortion.find('{') != std::string_view::npos)
                    diagnostics_.report(
                        Severity::Error, e.span.begin,
                        "a `{` may not appear in an interpolation format spec — "
                        "the spec runs to the hole's closing `}` (\xC2\xA7""18.5)");
            }
            // §18.5 (#746 R41-G): `{expression}` requires an expression; an
            // empty hole `{}` (or whitespace-only / `{:FORMAT}` with no
            // expression) was silently accepted as an empty contribution,
            // masking a missing-expression typo. Reject it.
            {
                bool blank = true;
                for (char bc : actualExpr)
                    if (!std::isspace(static_cast<unsigned char>(bc))) {
                        blank = false;
                        break;
                    }
                if (blank)
                    diagnostics_.report(
                        Severity::Error, e.span.begin,
                        "empty interpolation hole — `{...}` requires an "
                        "expression (§18.5)");
            }
            if (!actualExpr.empty()) {
                // Heap-allocate the source string so string_views inside the
                // sub-parsed expression AST remain valid through vector moves
                // (avoids SSO invalidation when the InterpPart is moved).
                auto srcOwned =
                    std::make_unique<std::string>(std::string(actualExpr));
                // §18.5 (v0.306, #4517): rebase the sub-lexer onto the hole's
                // real position in the file (raw[exprStart] is the first
                // character of the expression, right after the opening `{`),
                // so a diagnostic from inside the hole (e.g. a missing
                // mandatory-parenthesization "expected expression") points at
                // the hole instead of the file's 1:1.
                SourceLocation holeExprBase =
                    advanceLocation(e.span.begin, raw, exprStart);
                Lexer subLex(*srcOwned, diagnostics_, holeExprBase);
                Parser subPar(subLex, diagnostics_);
                auto expr = subPar.parseExpression();
                if (expr) {
                    ast::InterpPart ep;
                    ep.expr = std::move(expr);
                    ep.formatSpec = std::move(fmtSpec);
                    ep.exprSource = std::move(srcOwned);
                    e.parts.push_back(std::move(ep));
                }
            }
            continue;
        }
        // Non-verbatim escape: skip the escape char, let processStringText
        // handle the actual byte at codegen time — just copy the raw chars.
        if (!e.isVerbatim && c == '\\' && i + 1 < end) {
            literal.push_back(c);
            literal.push_back(raw[i + 1]);
            i += 2;
            continue;
        }
        literal.push_back(c);
        ++i;
    }
    // Trailing literal.
    if (!literal.empty()) {
        ast::InterpPart lp;
        lp.literal = std::move(literal);
        e.parts.push_back(std::move(lp));
    }
}

void Parser::advance() {
    if (!peeked_.empty()) {
        current_ = std::move(peeked_.front());
        peeked_.pop_front();
    } else {
        current_ = lexer_.next();
    }
}

const Token& Parser::peekAt(std::size_t k) {
    // k=0 returns the current token; k>=1 reads from the buffered lookahead,
    // filling it lazily from the lexer. Cheap for the small k typically
    // needed; the discriminator for `(…) => …` may scan to the matching `)`
    // before deciding lambda-vs-paren.
    if (k == 0) return current_;
    while (peeked_.size() < k) {
        peeked_.push_back(lexer_.next());
    }
    return peeked_[k - 1];
}

bool Parser::isKeyword(std::string_view text) const {
    return current_.kind == TokenKind::Keyword && current_.text == text;
}

bool Parser::isPunctuator(std::string_view text) const {
    return current_.kind == TokenKind::Punctuator && current_.text == text;
}

bool Parser::consumeKeyword(std::string_view text) {
    if (!isKeyword(text)) return false;
    advance();
    return true;
}

bool Parser::consumePunctuator(std::string_view text) {
    if (!isPunctuator(text)) return false;
    advance();
    return true;
}

// #9958 (§19.2): is the statement being parsed the ARM BODY itself?
//
// The same test reportMissingStmtSemicolon uses: the arm parser sets
// `armBodyDepth_` to the statement depth the arm body is parsed at, so the
// arm body's OWN statement is at `armBodyDepth_ == stmtDepth_`, while a
// NESTED statement (the body of an `if`/`while`/`for` arm body, or a
// statement inside the arm body's `do … end` block) is deeper.
bool Parser::inArmBody() const {
    return armBodyDepth_ == stmtDepth_ && armBodyAnchor_.line != 0;
}

// #9958 (§19.2): the token that ENDS an arm body when the statement's own
// terminating `;` is missing — the arm separator `,` (§19.2: "The
// statement's terminating `;` ends the arm body, and the arm separator `,`
// follows") or the construct's closer. None of them can begin an expression.
bool Parser::atArmBodyTerminator() const {
    return isPunctuator(",") || isKeyword("end") || isKeyword("catch") ||
           isKeyword("finally");
}

// #10102 (§19.2, §31.2.2, A.7 ArmBody): does a STATEMENT start at the current
// token? — the test BOTH arm bodies dispatch on.
//
// A.7's ArmBody admits three forms: an Expression, "a Statement whose
// terminating `;` ends the arm body", and a `do … end` block. §31.2.2 says a
// catch arm's body "uses the same shape as a `case` arm body", so the two arms
// admit the SAME forms.
//
// The Statement alternative is ANY statement, so the dispatch must recognise
// EVERY statement-leading keyword. A list that misses one sends a legal arm
// body down the EXPRESSION path, where parseExpression cannot read the
// keyword, and the parser then walks the rest of the file as if the keyword
// were part of the enclosing construct — the 30-plus-line diagnostic cascade
// issue #10102 reports (MEASURED on r30-c1: a catch arm whose body is an `if`
// drew 35 diagnostic lines, while the same shape in a `case` arm drew none).
//
// The set is the union of the keywords the two arms admitted before, so
// neither arm LOSES a shape it admitted: `return`/`var`/`const`/`using`/
// `yield`/`break`/`continue`/`await` (the catch arm's list) and `if`/`while`/
// `for`/`try` (the `case` arm's list).
//
// `record`/`enum` are in the set because a LOCAL TYPE DECLARATION is a
// STATEMENT (fix #10121). A.6: `Statement ::= … | LocalTypeDecl` and
// `LocalTypeDecl ::= RecordDecl | EnumDecl`; §21.10 (v0.361) says where the
// declaration may appear: "`LocalTypeDecl` is admitted wherever a `Statement`
// is: method, constructor, destructor, and accessor bodies, lambda `do`-bodies,
// `do … end` blocks, loop bodies, and STATEMENT-POSITION ARM BODIES." A.7's
// `ArmBody ::= Expression | Statement | "do" Statement* "end"` admits it as the
// Statement alternative, and §31.2.2 says a catch arm's body "uses the same
// shape as a `case` arm body". §21.10 adds that "`record` and `enum` are
// reserved (§1.4, Appendix B.1) and begin no other statement, so the statement
// reading commits at the first token and no existing program changes meaning" —
// which is exactly why the two keywords can join this list: nothing that
// parses today changes meaning, and a legal arm body no longer falls to the
// EXPRESSION path (where `parseExpression` cannot read the keyword, and the
// parser then walks the rest of the file — MEASURED on r30-c1: a catch arm
// whose body is a local `record` declaration drew 7 diagnostic lines, and the
// `case`-arm twin of the very same shape drew 10).
//
// `do` is NOT in the set: it is the block form (ArmBody form 3), and each arm
// dispatches it BEFORE this test. `throw` is not in the set either: A.7's
// ThrowExpr makes it an EXPRESSION, so the expression path reads it (and a
// bare `throw` re-raise, §31.2.4, needs no statement dispatch). `when` is not
// in the set either: it is not a statement at all (A.6's Statement production
// has no `when`; §19.4's `when` is an arm GUARD, and the `when`-led statement
// and expression are both retired, v0.289).
//
// #9970 (§19.2, A.6, A.7 ArmBody, v0.361): `case` IS in the set. A.7's
// ArmBody is "Expression | Statement | "do" Statement* "end"", and A.6's
// Statement production includes `CaseStmt` — so a statement-position `case`
// is a legal arm body, in a `case` arm (A.6 CaseStmt) and in a catch arm
// (§31.2.2: "A catch arm's body uses the same shape as a `case` arm body").
// §19.2 says the same in prose: an arm body is "A single statement … Valid
// in *statement-position* `case` only. The statement's terminating `;` ends
// the arm body, and the arm separator `,` follows."
//
// The keyword is unambiguous here: the EXPRESSION-position `case` is the
// parenthesized ATOM `(case … of …)` (§19.7, v0.208), which starts with `(`,
// so a BARE `case` keyword in arm-body position can only be the A.6
// statement. (The retired pre-v0.208 bare `end`-closed expression spelling is
// still rejected wherever it appears — the change only moves the ARM-BODY
// position off the expression path.)
bool Parser::atArmBodyStatementStart() const {
    if (current_.kind != TokenKind::Keyword) return false;
    const std::string_view text = current_.text;
    return text == "return"  || text == "var"     || text == "const"  ||
           text == "using"   || text == "for"     || text == "while"  ||
           text == "if"      || text == "break"   || text == "continue" ||
           text == "try"     || text == "yield"   || text == "await"  ||
           text == "record"  || text == "enum"    || text == "case";
}

// #9958 (§19.2, A.7 ArmBody): report a statement's missing terminating `;`.
//
// The ordinary report points at the token that SHOULD have carried the `;` —
// the token after the statement. That is right for a statement in a statement
// list. It is wrong for a statement that IS a case/catch ARM BODY: §19.2
// says the statement's terminating `;` ends the arm body and the arm
// separator `,` follows, so the missing `;` is a mistake AT THE ARM. The
// ordinary location for the LAST arm is the construct's `end` — a line away
// from the mistake (MEASURED: the #9958 repro reported 8:5 for a mistake at
// 7:12, and the author searched the wrong lines).
//
// So when the statement being parsed IS the arm body, the diagnostic is
// anchored at the arm and names the arm-body construct and its two sanctioned
// shapes (§19.2: "An expression", "A single statement", "A `do … end` block").
// `armBodyDepth_` is the statement-nesting depth the arm body is parsed at, so
// a NESTED statement's own missing `;` (the body of an `if`/`while`/`for` arm
// body) is still reported at that nested statement.
// `ordinaryMsg` is the ORDINARY statement-list message for this statement —
// the text the caller uses outside an arm body. It is reported VERBATIM at the
// token that should have carried the `;`, so that the message text stays
// greppable in src/ (the stale-needle sweep reads it there).
void Parser::reportMissingStmtSemicolon(std::string_view ordinaryMsg) {
    if (inArmBody()) {
        diagnostics_.report(
            Severity::Error, armBodyAnchor_,
            "expected ';' after the arm-body statement — an arm body that is "
            "a statement ends with the statement's `;` (`=> return 2;`); the "
            "other arm-body form is a `do … end` block (\xc2\xa7""19.2, A.7 "
            "ArmBody)");
        armBodyDepth_ = -1;  // consumed
        return;
    }
    diagnostics_.report(Severity::Error, current_.location,
                        std::string(ordinaryMsg));
}

// §1.3 / §17.13 / A.1 / B.1 (v0.244, proposal 0083; #3049). The bare `_` is a
// reserved TOKEN — "held out of the identifier namespace like a punctuation
// symbol" (B.1) — so §17.13's rejected-position list is grammatical, not a
// name-resolution rule: "every declaration named `_` — a method or constructor
// parameter …, a field, property, method, type, module, enum constant, choice
// case, loop label …, or alias" is a compile error "whose diagnostic names the
// sanctioned forms". This is that diagnostic; each caller supplies the slot
// name and, where the position has one, its specific remedy.
void Parser::reportDiscardNotDeclarable(std::string_view what,
                                        std::string_view remedy) {
    std::string msg = "`_` is the reserved discard token and cannot be used as a ";
    msg += what;
    msg += " name — it is never declarable and never readable as a name "
           "(§1.3, §17.13)";
    if (remedy.empty()) {
        msg += "; choose a name";
    } else {
        msg += "; ";
        msg += remedy;
    }
    diagnostics_.report(Severity::Error, current_.location, std::move(msg));
    advance();  // consume the `_` so one token does not cascade
}

// §1.4 / Appendix B.1 (v0.361): a reserved word used as a NAME.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in specific
// syntactic positions." Appendix B.1 lists the unconditionally reserved words,
// and every name slot of the grammar admits only an Identifier: A.4's
// `Param ::= ParamModifiers? Identifier ":" Type`, A.7's
// `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` and A.3's
// `PositionalField ::= Identifier ":" Type`.
//
// The word is reported at ITS OWN token — the construct the author wrote —
// and `slot` names that construct ("a parameter", "a lambda parameter", "a
// positional field"), so the diagnostic says what the word was used as
// instead of leaving the author to guess which slot was meant (issues #9955,
// #9971).
void Parser::reportReservedWordName(std::string_view word,
                                    std::string_view slot) {
    std::string msg = "`";
    msg += word;
    msg += "` is a reserved word and cannot be ";
    msg += slot;
    msg += " name (\xc2\xa7""1.4, Appendix B.1); rename it";
    diagnostics_.report(Severity::Error, current_.location, std::move(msg));
}

// The same report for a name that BINDS in the scope being parsed: the word
// is remembered for the declaration being parsed, so a later use of the same
// word in expression position reads the name the declaration introduced (see
// `isReservedWordName`) instead of cascading "expected expression" at every
// use in the body (issue #9955).
//
// Only the words the slot's own MODIFIER branch can swallow are recorded (the
// caller checks that): a keyword that begins an expression form of its own
// (`owned` is A.7's MarkedTransfer marker) keeps that reading.
void Parser::reportReservedWordBindingName(std::string_view word,
                                           std::string_view slot) {
    reportReservedWordName(word, slot);
    reservedWordNames_.push_back(word);
}

// §1.4 / Appendix B.1 (v0.361): REMEMBER a reserved word a name slot reported
// as a NAME, so a later use of the same word in expression position reads the
// name the declaration introduced instead of cascading "expected expression" at
// every use in the body (issues #9955, #9983).
//
// A keyword that BEGINS AN EXPRESSION FORM OF ITS OWN keeps that reading and
// is therefore NOT remembered: A.5's NewExpr (`new Type "(" … ")"`), A.7's
// LambdaExpr (`lambda "(" … ")" => …`) and its `async` prefix commit at the
// first token, so remembering one of them would steal the reading the word
// has everywhere else. A.7's MarkedTransfer (`owned Identifier`, §28.8.1) is
// the one such form the USE site already guards (see `isReservedWordName`'s
// callers), so `owned` IS remembered and a bare `owned` reads the name.
void Parser::rememberReservedWordName(std::string_view word) {
    if (word == "new" || word == "lambda" || word == "async") return;
    reservedWordNames_.push_back(word);
}

// The companion test for `reportReservedWordBindingName`.
bool Parser::isReservedWordName(std::string_view word) const {
    for (std::string_view name : reservedWordNames_) {
        if (name == word) return true;
    }
    return false;
}

// §22.3 / A.4 / A.7 (v0.361, #9993): the MODIFIER vocabulary of a parameter
// declaration — `ref`, `out` (with A.7's `"out" "owned"?` compound) and
// `owned`.
//
// The current token is one of those words AND a NAME can follow it — the name
// it would modify (an Identifier) or the bare ignore `_`. A modifier is
// always followed by the name it modifies, so the word is the NAME exactly
// when no name follows it: `out: int` (the word followed by the ':' of its
// own field) names a field, `out x` modifies one. This is the same test the
// lambda-parameter path uses (Parser_Exprs.cpp), so the two slots read a
// modifier the same way.
//
// The MODIFIER RUN (issue #10015): the words in SEQUENCE — `ref out body` is a
// run of two modifiers, not a name. A run is the modifier exactly when a NAME
// follows its LAST word; §22.3's `out owned` compound is the modifier even
// when no name follows it (the two words are what the author wrote). A run is
// ONE mistake (the slot admits no modifier at all), so it is reported once and
// consumed as a whole.
bool Parser::parameterModifierFollowsName() {
    // The run's words, and its last two (the `out owned` compound).
    std::size_t words = 0;
    bool prevWasOut = false;
    bool lastWasOwned = false;
    bool lastWasOut = false;
    while (true) {
        const Token& t = peekAt(words);
        bool isModifier = false;
        if (t.kind == TokenKind::Identifier) {
            // A.3 ParamModifiers' `"scoped"` is CONTEXTUAL (Appendix B.2): it is
            // lexed as an Identifier, so it is the modifier exactly when a name
            // follows it; a field NAMED `scoped` is followed by its own ':'
            // (issue #10014).
            if (t.text == "scoped") {
                const Token& n = peekAt(words + 1);
                isModifier = n.kind == TokenKind::Identifier ||
                             n.kind == TokenKind::Discard;
            }
        } else if (t.kind == TokenKind::Keyword) {
            isModifier = t.text == "ref" || t.text == "out" ||
                         t.text == "owned";
        }
        if (!isModifier) break;
        prevWasOut = lastWasOut;
        lastWasOwned = (t.text == "owned");
        lastWasOut = (t.text == "out");
        ++words;
    }
    if (words == 0) return false;
    // §22.3: "The combination `out owned` is the only modifier compound" — the
    // compound is the modifier even when no name follows it.
    if (words >= 2 && lastWasOwned && prevWasOut) return true;
    const Token& after = peekAt(words);
    return after.kind == TokenKind::Identifier || after.kind == TokenKind::Discard;
}

// §22.3 / A.4 / A.5 / A.7 (v0.361, #10086, #10132, #10133): the MODIFIER RUN
// of a parameter declaration.
//
// A.4's `ParamModifiers ::= "ref" | "out" "owned"? | "owned" | "scoped"` (and
// A.5's FuncParamMods, the set A.7's `LambdaParam ::= FuncParamMods?
// Identifier (":" Type)?` uses) admit ONE modifier: §22.3 — "The combination
// `out owned` is the only modifier compound; the others are mutually
// exclusive."
//
// The words are `ref` / `out` / `owned` in sequence, plus the contextual
// `scoped` (Appendix B.2) when the slot's own test says so — `scoped` is
// lexed as an Identifier, so it is the modifier exactly when a name follows
// it (issue #10014) — or when another MODIFIER word follows it (issue
// #10133).
//
// The SLOTS' rules differ, so the SLOT is a PARAMETER and there is ONE
// mechanism (issue #10132): A.4's / A.7's slot takes the contextual `scoped`
// as the modifier exactly when a NAME follows it (an Identifier or the bare
// ignore `_`), while A.5's function-type slot takes it exactly when the next
// token can BEGIN a FuncParamType (an Identifier, `(` or `[`).
std::size_t Parser::parameterModifierRunLength(ModifierSlot slot) {
    std::size_t words = 0;
    while (true) {
        const Token& t = peekAt(words);
        if (t.kind == TokenKind::Keyword) {
            // §22.3's parameter modifiers.
            if (t.text != "ref" && t.text != "out" && t.text != "owned") break;
            ++words;
            continue;
        }
        if (t.kind == TokenKind::Identifier && t.text == "scoped") {
            // `scoped` is CONTEXTUAL (Appendix B.2): it is the modifier
            // exactly when the slot's own test says so; a parameter NAMED
            // `scoped` is followed by its own ':' (issue #10014).
            const Token& n = peekAt(words + 1);
            if (n.kind == TokenKind::Keyword &&
                (n.text == "ref" || n.text == "out" || n.text == "owned")) {
                // §1.4 (v0.361, #10133): a RESERVED word may not be used as
                // an identifier, so a modifier word behind `scoped` means
                // `scoped` is NOT the name — the name slot admits an
                // Identifier only (A.4's `Identifier ":" Type`, A.7's
                // `Identifier (":" Type)?`), and a reserved word is not one.
                // The slot's only reading left is the modifier PAIR
                // (`scoped owned item: Widget`), which §22.3 rejects: the
                // combination `out owned` is the only modifier compound, the
                // others are mutually exclusive.
                ++words;
                continue;
            }
            // The CONTEXTUAL `scoped` (Appendix B.2) is the modifier exactly
            // when the slot's own test says so:
            //  - A.4's / A.7's slot: a NAME follows it — an Identifier or the
            //    bare ignore `_`;
            //  - A.5's function-type slot: the next token can BEGIN a
            //    FuncParamType — an Identifier (a named parameter or a
            //    NamedType) or `(` / `[`.
            const bool scopedIsModifier =
                slot == ModifierSlot::Named
                    ? (n.kind == TokenKind::Identifier ||
                       n.kind == TokenKind::Discard)
                    : (n.kind == TokenKind::Identifier ||
                       (n.kind == TokenKind::Punctuator &&
                        (n.text == "(" || n.text == "[")));
            if (!scopedIsModifier) break;
            ++words;
            continue;
        }
        break;
    }
    return words;
}

// §22.3 (v0.361, #10086, #10132): an ILL-ORDERED modifier RUN.
//
// A parameter slot admits ONE modifier (§22.3), and the only compound of two
// is `out owned`. So a RUN of two or more modifier words is a mistake — the
// author wrote a modifier PAIR the section does not admit.
//
// The pair is the mistake only when a NAME follows it: the name slot holds
// ONE word (A.4's `Identifier ":" Type`, A.7's `Identifier (":" Type)?`), so
// with a name behind the pair the pair cannot be the name slot's content —
// the second word is not the NAME, and the name is the word behind the pair.
// Without a name behind it, the second word may be the reserved word used as
// the NAME (`ref owned: int`, issues #9955 / #9971 / #10078) or the compound's
// second half (`out owned: int`, issue #9994) — those readings are kept.
//
// A.5's function-type slot differs: its name slot is OPTIONAL and may be a
// bare NamedType, so THAT slot's test is an IDENTIFIER behind the run — the
// name (`x: int`) or the NamedType (`Holder`) — while a bare type behind it
// (`int`) is not: the name slot is then empty and the word is the
// parameter's type (issue #10132).
//
// `out owned` is the compound, so it is never ill-ordered.
bool Parser::parameterModifierRunIsIllOrdered(ModifierSlot slot) {
    const std::size_t words = parameterModifierRunLength(slot);
    if (words < 2) return false;
    // §22.3: "The combination `out owned` is the only modifier compound; the
    // others are mutually exclusive."
    if (words == 2 && peekAt(0).text == "out" && peekAt(1).text == "owned") {
        return false;
    }
    const Token& after = peekAt(words);
    if (slot == ModifierSlot::Named) {
        // A NAME behind the run — the name the author wrote after the pair.
        return after.kind == TokenKind::Identifier ||
               after.kind == TokenKind::Discard;
    }
    // A.5's name slot is OPTIONAL and may be a bare NamedType, so this slot's
    // test is an IDENTIFIER behind the run — the name (`x:int`) or the
    // NamedType (`Holder`) — while a bare type behind it (`int`) is not.
    return after.kind == TokenKind::Identifier;
}

// §22.3 (v0.361, #10086, #10132): report an ill-ordered modifier run.
//
// ONE diagnostic, AT the run's FIRST word, naming the words the author wrote
// — the pair is the mistake, and the name behind it is the name. The run is
// CONSUMED as a whole, so the name behind it still parses and the parameter
// list does not cascade into the follow-on diagnostics (issue #10086).
void Parser::reportIllOrderedModifierRun(ModifierSlot slot,
                                          const char* slotName) {
    const std::size_t words = parameterModifierRunLength(slot);
    std::string modifier;
    const SourceLocation loc = current_.location;
    // The CONTEXTUAL `scoped` (Appendix B.2) is the only run word that is not
    // a reserved word, and §22.3's rule is quoted in full for it: the
    // harvested corpus case for that shape
    // (tests/conformance/rules/cases/s22_3_0014.bzl) states the rule's own
    // wording — "the others are mutually exclusive" — as the diagnostic it
    // expects (issue #10133).
    const bool contextualScoped = current_.text == "scoped";
    for (std::size_t i = 0; i < words; ++i) {
        if (!modifier.empty()) modifier += ' ';
        modifier += current_.text;
        advance();
    }
    std::string msg = "`";
    msg += modifier;
    msg += "` is not a valid ";
    msg += slotName;
    msg += " modifier \xe2\x80\x94 `out owned` is the only modifier compound";
    if (contextualScoped) {
        msg += "; the others are mutually exclusive";
    }
    msg += " (\xc2\xa7""22.3); keep one modifier";
    diagnostics_.report(Severity::Error, loc, std::move(msg));
}

// §22.3 / Appendix A.3 (v0.361, #9993): a parameter MODIFIER written in a
// slot that admits none.
//
// A.3's `PositionalField ::= Identifier ":" Type` carries no modifier at all:
// §28.1's list of the positions `owned` may appear in does not include a
// record's positional field (§9.7 — a record carries no disposal obligation),
// and `ref` / `out` are §22.3's parameter modifiers, which a field is not.
// So the word the author wrote in that slot is the modifier they tried to
// write, not the name they meant: the diagnostic says so, AT the modifier,
// and the word is consumed so the name that follows still parses and the
// field list does not cascade into "expected ':' after positional field name"
// and "expected ')' to close positional / primary-ctor list" (issue #9993).
//
// `out owned` is §22.3's only modifier compound, so its two words are
// reported as one modifier. A RUN of modifier words (issue #10015) is the
// same mistake written twice — the slot admits no modifier, so the run is ONE
// mistake: its words are reported as one modifier (the author deletes all of
// them) and consumed as one, so the NAME behind them still parses.
void Parser::reportPositionalFieldModifier(const char* slot) {
    std::string modifier;
    const SourceLocation loc = current_.location;
    while (true) {
        // The current word is a modifier word (the caller checked).
        if (!modifier.empty()) modifier += ' ';
        modifier += current_.text;
        advance();
        // The next word of the run, if any.
        if (current_.kind == TokenKind::Identifier) {
            // `scoped` is CONTEXTUAL (Appendix B.2): the modifier exactly when
            // a NAME follows it (issue #10014).
            if (current_.text != "scoped") break;
            const Token& n = peekAt(1);
            if (n.kind != TokenKind::Identifier && n.kind != TokenKind::Discard) break;
            continue;
        }
        if (current_.kind != TokenKind::Keyword) break;
        if (current_.text != "ref" && current_.text != "out" &&
            current_.text != "owned") {
            break;
        }
    }
    std::string msg = "`";
    msg += modifier;
    msg += "` is a parameter modifier and ";
    msg += slot;
    msg += " takes no modifier (\xc2\xa7""22.3, Appendix A.3); drop it";
    diagnostics_.report(Severity::Error, loc, std::move(msg));
}

// A.4 `ArgModifiers ∈ { ref | out var? | out using var | scoped }`: the
// marker word is followed by its PAYLOAD — the argument's expression (an
// Identifier) or the marker's own `var` / `using` forms. A reserved word in
// that position is the MARKER (`out <ident>`), not the name the declaration
// introduced, so the legal call-site spelling keeps its reading (issue
// #9971).
//
// `owned` is NOT a call-site marker: A.4's ArgModifiers have no `owned`
// alternative (the call-site transfer marker is `move` inside the argument
// EXPRESSION, §22.3 / §28.8.1), and `owned <ident>` is A.7's MarkedTransfer
// expression form — so `owned` keeps the name reading and the marked
// transfer keeps its own.
bool Parser::argumentModifierPayloadFollows() {
    if (current_.text != "ref" && current_.text != "out") return false;
    const Token& next = peekAt(1);
    if (next.kind == TokenKind::Identifier) return true;
    // `out var x` and `out using var x` are the marker's own forms.
    return current_.text == "out" && next.kind == TokenKind::Keyword &&
           (next.text == "var" || next.text == "using");
}

// §1.6 / v0.170 (#1374): uniform end-label for keyword-labelled constructs.
// The keyword after `end` is optional; when present it must match the
// construct's introducing keyword. If a different keyword from the known
// end-label set appears, a mismatch diagnostic is emitted and it is consumed
// so the `;` terminator can still be found.
void Parser::consumeOptionalEndKeyword(std::string_view expected) {
    if (current_.kind != TokenKind::Keyword) return; // bare `end;` — always valid
    if (current_.text == expected) {
        advance(); // label matches
        return;
    }
    // Only report a mismatch when the token is plausibly an end-label attempt
    // (i.e. it belongs to the known set of construct-introducing keywords that
    // are valid end-labels). Other keywords are left for the caller so that
    // `end` followed by the next statement's keyword does not produce a spurious
    // diagnostic.
    static constexpr std::string_view kEndLabelKws[] = {
        "if", "while", "for", "do", "try",
        "case", "when", "extension", "extern",
    };
    for (auto kw : kEndLabelKws) {
        if (current_.text == kw) {
            std::string msg = "end label '";
            msg += current_.text;
            msg += "' does not match the construct keyword '";
            msg += expected;
            msg += "'";
            diagnostics_.report(Severity::Error, current_.location, std::move(msg));
            advance(); // consume for error recovery
            return;
        }
    }
    // Not a recognised end-label keyword — leave it untouched.
}

void Parser::consumeOptionalLoopEndLabel(std::string_view keyword,
                                         std::string_view loopLabel) {
    // §1.6 / §21.5 (v0.201): closer rules for loop statements. An Identifier is
    // treated as a closer-label attempt only when a matching label OR when it is
    // immediately followed by `;` — otherwise it is left for the caller so a
    // missing-semicolon (`… end` then the next statement) keeps its old recovery.
    const bool identCloser =
        current_.kind == TokenKind::Identifier &&
        (current_.text == loopLabel ||
         (peekNext().kind == TokenKind::Punctuator && peekNext().text == ";"));
    if (!loopLabel.empty()) {
        // Named construct: `end scan;` or bare `end;`.
        if (identCloser) {
            if (current_.text == loopLabel) {
                advance(); // label matches
            } else {
                std::string msg = "end label '";
                msg += current_.text;
                msg += "' does not match the loop label '";
                msg += loopLabel;
                msg += "'; close with 'end ";
                msg += loopLabel;
                msg += ";' or 'end;'";
                diagnostics_.report(Severity::Error, current_.location,
                                    std::move(msg));
                advance(); // consume for error recovery
            }
            return;
        }
        // The introducing keyword closer does NOT apply to a named loop.
        if (current_.kind == TokenKind::Keyword && current_.text == keyword) {
            std::string msg = "this loop is named '";
            msg += loopLabel;
            msg += "'; close with 'end ";
            msg += loopLabel;
            msg += ";' or 'end;', not 'end ";
            msg += keyword;
            msg += ";' (§1.6/§21.5)";
            diagnostics_.report(Severity::Error, current_.location,
                                std::move(msg));
            advance(); // consume for error recovery
            return;
        }
        // Bare `end;` (a `;` or anything else) — always valid; leave untouched.
        return;
    }
    // Unlabeled loop: `end for;`/`end while;` or bare `end;`.
    if (current_.kind == TokenKind::Keyword && current_.text == keyword) {
        advance(); // keyword closer matches
        return;
    }
    // An identifier closer on an unlabeled loop is a mismatch — the loop has no
    // name to repeat (§1.6). Report only when it is clearly a closer attempt.
    if (identCloser) {
        std::string msg = "end label '";
        msg += current_.text;
        msg += "' does not match: this '";
        msg += keyword;
        msg += "' loop is unlabeled — close with 'end ";
        msg += keyword;
        msg += ";' or 'end;'";
        diagnostics_.report(Severity::Error, current_.location, std::move(msg));
        advance(); // consume for error recovery
        return;
    }
    // A mismatched keyword closer (e.g. `end while;` on a `for`): reuse the
    // known-keyword mismatch diagnostic path.
    consumeOptionalEndKeyword(keyword);
}

} // namespace bezel
