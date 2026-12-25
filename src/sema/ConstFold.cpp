#include "sema/ConstFold.hpp"

#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>

#include "common/IntLiteral.hpp"

namespace bezel::sema {

namespace {

// fix #11348 / #11349 (§4.2 / §4.3 / §6.2, v0.376): the bit width of an
// integer primitive, and whether it is unsigned. 0 / false for a
// non-integer primitive.
int intPrimitiveWidth(PrimitiveType p) {
    using P = PrimitiveType;
    switch (p) {
        case P::Byte: case P::SByte:  return 8;
        case P::Short: case P::UShort: return 16;
        case P::Int: case P::UInt:     return 32;
        case P::Long: case P::ULong:   return 64;
        default:                       return 0;
    }
}

bool intPrimitiveUnsigned(PrimitiveType p) {
    using P = PrimitiveType;
    return p == P::Byte || p == P::UShort || p == P::UInt || p == P::ULong;
}

// §4.2: the type an integer literal has. A suffix names it (`L`/`l` — long,
// `u`/`U` — uint, both — ulong); without one it is `int` when the magnitude
// fits, and otherwise a TARGET-TYPED integer constant (§4.2) whose type the
// context decides — not decidable from the literal alone, so nullopt.
std::optional<PrimitiveType> intLiteralType(std::string_view text) {
    std::string_view t = text;
    bool isLong = false, isUnsigned = false;
    if (!t.empty() && (t.back() == 'L' || t.back() == 'l')) {
        isLong = true;
        t.remove_suffix(1);
    }
    if (!t.empty() && (t.back() == 'u' || t.back() == 'U')) {
        isUnsigned = true;
        t.remove_suffix(1);
    }
    if (isLong && isUnsigned) return PrimitiveType::ULong;
    if (isLong) return PrimitiveType::Long;
    if (isUnsigned) return PrimitiveType::UInt;
    const std::int64_t mag = common::parseIntLiteral(text);
    if (mag < 0 || mag > 2147483647LL) return std::nullopt;
    return PrimitiveType::Int;
}

// §4.3 / §4.4: the type a floating-point literal has — `double`, `float`
// (an `f` suffix) or `decimal` (an `m` suffix).
PrimitiveType floatLiteralType(std::string_view text) {
    if (text.empty()) return PrimitiveType::None;
    const char suf = (char)std::tolower((unsigned char)text.back());
    if (suf == 'm') return PrimitiveType::Decimal;
    if (suf == 'f') return PrimitiveType::Float;
    return PrimitiveType::Double;
}

// §6.2: the type a binary arithmetic or bitwise operation has over two
// operand types. The floats promote in the order decimal > double > float;
// two integers keep the wider one, and a mixed-signedness pair is the
// §6.2 "constant operand across signedness" case, which this shape-only
// reading does not decide (nullopt).
std::optional<PrimitiveType> arithmeticResultType(
    std::optional<PrimitiveType> left, std::optional<PrimitiveType> right) {
    using P = PrimitiveType;
    if (!left || !right) return std::nullopt;
    if (*left == P::Decimal || *right == P::Decimal) {
        if (*left == P::Decimal && *right == P::Decimal) return P::Decimal;
        return std::nullopt;  // §6.2: `double` beside `decimal` is an error
    }
    if (*left == P::Double || *right == P::Double) return P::Double;
    if (*left == P::Float || *right == P::Float) return P::Float;
    const int lw = intPrimitiveWidth(*left), rw = intPrimitiveWidth(*right);
    if (lw == 0 || rw == 0) return std::nullopt;
    if (intPrimitiveUnsigned(*left) != intPrimitiveUnsigned(*right))
        return std::nullopt;  // §6.2's signedness case — not decidable here
    return lw >= rw ? *left : *right;
}

}  // namespace

// fix #11348 / #11349 (§4.2 / §4.3 / §4.4 / §6.2, v0.376): the primitive
// type of a constant expression, decided from its AST shape.
std::optional<PrimitiveType> constantExprType(
    const ast::Expr& e,
    const ConstRefTypeResolver& typeOfRef,
    int depth) {
    if (depth > 32) return std::nullopt;
    if (auto* il = dynamic_cast<const ast::IntLiteralExpr*>(&e))
        return intLiteralType(il->text);
    if (auto* fl = dynamic_cast<const ast::FloatLiteralExpr*>(&e))
        return floatLiteralType(fl->text);
    if (dynamic_cast<const ast::CharLiteralExpr*>(&e))
        return PrimitiveType::Char;
    if (dynamic_cast<const ast::BoolLiteralExpr*>(&e))
        return PrimitiveType::Bool;
    if (dynamic_cast<const ast::StringLiteralExpr*>(&e) ||
        dynamic_cast<const ast::VerbatimStringExpr*>(&e))
        return PrimitiveType::String;
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e)) {
        if (u->op == "not") return PrimitiveType::Bool;
        if (!u->operand) return std::nullopt;
        if (u->op == "~") {
            // §6.5: the complement's type is its operand's.
            return constantExprType(*u->operand, typeOfRef, depth + 1);
        }
        if (u->op == "-" || u->op == "+" || u->op == "move")
            return constantExprType(*u->operand, typeOfRef, depth + 1);
        return std::nullopt;
    }
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (!b->left || !b->right) return std::nullopt;
        const std::string_view op = b->op;
        if (op == "=" || op == "<>" || op == "<" || op == ">" || op == "<=" ||
            op == ">=")
            return PrimitiveType::Bool;
        if (op == "and" || op == "or") return PrimitiveType::Bool;
        if (op == "+" || op == "-" || op == "*" || op == "/" || op == "mod" ||
            op == "%" || op == "&" || op == "|" || op == "^") {
            return arithmeticResultType(
                constantExprType(*b->left, typeOfRef, depth + 1),
                constantExprType(*b->right, typeOfRef, depth + 1));
        }
        if (op == "<<" || op == ">>") {
            // fix #11349 (§6.5, v0.376): "A shift's result type is the type
            // of its left operand. The right operand supplies only the shift
            // count: it does not participate in the mixed-type promotion of
            // §6.2" — so `1u << 31` is a `uint`, and `~(1u << 31)` is the
            // `uint` complement (2147483647), not the `int` one. The shift
            // is not promoted with its count.
            return constantExprType(*b->left, typeOfRef, depth + 1);
        }
        return std::nullopt;
    }
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        if (!c->condition || !c->thenValue || !c->elseValue)
            return std::nullopt;
        return constantExprType(*c->thenValue, typeOfRef, depth + 1);
    }
    if (dynamic_cast<const ast::IdentifierExpr*>(&e) ||
        dynamic_cast<const ast::MemberAccessExpr*>(&e))
        return typeOfRef ? typeOfRef(e) : std::nullopt;
    return std::nullopt;
}

// per §6.5 (#1210; domain rule since v0.242, #3045; result truncation since
// v0.247, #3078): the shift count's domain is bounded by the LEFT operand's
// bit width. This helper infers that width purely from the AST shape, without
// a type-checker context:
//   • an integer literal is `int` (32-bit) by default per §2, and `long`
//     (64-bit) when suffixed with `L` or `l` (with or without a preceding `u`/
//     `U`);
//   • unary +/-/~ on a known-width sub-expression inherits that width;
//   • a binary arithmetic/bitwise expression whose BOTH sides have the same
//     known width inherits that width (Bezel has no implicit integer widening);
//   • any other form (identifier naming a const, cast, …) returns 0, meaning
//     "unknown" — the caller cannot decide the domain for those here, and the
//     typed check in ExprTypecheck (which does know the operand's type) covers
//     them.
// Only 32/64 are returned for literal-arithmetic; 8/16 require type
// information that is not available at this level.
static int inferIntWidthBitsForShift(const ast::Expr& e) {
    if (auto* il = dynamic_cast<const ast::IntLiteralExpr*>(&e)) {
        // fix #3078 (§6.5 / §17.14, v0.247): an `L`/`l` literal suffix widens
        // the literal to `long` (64-bit), so `1L << 63` has domain `0..63`
        // (the long literal's source width), not `0..31`. Without this the
        // count was checked against 32 and the in-domain `1L << 63` folded
        // to nullopt, indistinguishable from the genuine fault `1L << 64`.
        std::string_view text = il->text;
        if (!text.empty() && (text.back() == 'L' || text.back() == 'l'))
            return 64;
        return 32;
    }
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e))
        return u->operand ? inferIntWidthBitsForShift(*u->operand) : 0;
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        // Both operands must agree on a known width; any unknown → 0.
        int lw = b->left  ? inferIntWidthBitsForShift(*b->left)  : 0;
        int rw = b->right ? inferIntWidthBitsForShift(*b->right) : 0;
        return (lw != 0 && rw != 0) ? lw : 0;
    }
    // IdentifierExpr or any other form: width needs a type-checker pass.
    return 0;
}

// Sibling of inferIntWidthBitsForShift for the LEFT operand's SIGNEDNESS —
// drives the post-fold result truncation in fix #3078. Returns true for a
// signed integer literal (the default per §2: `int`/`long`), false for an
// unsigned literal (any `u`/`U` suffix). Same AST-shape-only discipline as
// the width helper: any non-literal form returns true (the common case;
// the typed check uses the actual type).
static bool inferIntSignednessForShift(const ast::Expr& e) {
    if (auto* il = dynamic_cast<const ast::IntLiteralExpr*>(&e)) {
        std::string_view text = il->text;
        // Strip the optional L/l suffix first, so `1uL` reads as `1u`.
        if (!text.empty() && (text.back() == 'L' || text.back() == 'l'))
            text.remove_suffix(1);
        // A trailing `u`/`U` marks the literal as unsigned.
        if (!text.empty() && (text.back() == 'u' || text.back() == 'U'))
            return false;
        return true;
    }
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e))
        return u->operand ? inferIntSignednessForShift(*u->operand) : true;
    return true;  // unknown — default signed (matches the `int` literal rule)
}

// fix #3078 (§6.5 / §17.14, v0.247): a shift's RESULT is truncated to the
// LEFT operand's bit width, with sign extension for signed types — the
// per-§6.5 "bits shifted beyond the left operand's width are discarded
// silently" rule, applied to the `long long` fold so the destination-type
// range check sees a value that IS representable in the destination (e.g.
// `1 << 31` → -2147483648 on `int`, not the unrepresentable `2147483648`
// from the unchecked 64-bit shift). `bits` is the LEFT operand's width
// (8/16/32/64); `signedLeft` is the LEFT operand's signedness. Returns
// `raw` unchanged when `bits >= 64` (the natural `long long` width) or
// `bits <= 0` (unknown).
static long long truncateShiftFoldToLeftWidth(
    long long raw, int bits, bool signedLeft) {
    if (bits <= 0 || bits >= 64) return raw;
    long long mask = (1LL << bits) - 1;
    long long truncated = raw & mask;
    if (signedLeft && (truncated & (1LL << (bits - 1)))) {
        // Re-extend the high bit as a sign, so the value fits `long long`
        // the same way it would fit the destination signed type.
        truncated -= (1LL << bits);
    }
    return truncated;
}

std::optional<long long> foldIntConst(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth,
    std::function<std::optional<long long>(
        const ast::Expr& base, std::string_view member, bool& errorSeen)>
        resolveMemberAccess,
    const ConstRefTypeResolver* typeOfRef,
    const ConstIfDecider* decider) {
    if (depth > 64) return std::nullopt;  // cyclic / runaway const reference

    // Integer literal — the leaf case.
    // fix #2936 (grammar A.8 / §4.2 / §15.1, v0.240): decode the lexeme with
    // the ONE literal parser (common::parseIntLiteral), which codegen has
    // always used.
    //
    // This arm used to be `std::stoll(text)` — a BASE-10 parse. Grammar A.8
    // admits `0x`/`0b` bases and `_` digit separators in every base, and
    // base-10 `stoll` handles none of them. Worse, it does not FAIL on them: it
    // reads the leading `0` of `0x60` and stops at the `x`, returning 0 with no
    // exception, so neither `catch` below could fire and the caller received a
    // confidently wrong constant. Measured through §15.1 inline-array sizes:
    // `[0x5]int` and `[0b101]int` folded to 0 (a loud false reject — "an
    // inline-array size must be greater than 0"), while `[5_0]int` folded to 5
    // and `[0x3 + 2]int` folded to 2 — SILENTLY wrong array sizes.
    //
    // `parseIntLiteral` also subsumes the #749 `ulong` case the old `catch
    // (out_of_range)` arm existed for: it parses the bare magnitude with
    // `strtoull`, so the whole [0, 2^64) range keeps its bit pattern and there
    // is nothing left to fall back FROM. A leaf literal is always non-negative
    // (a leading `-` is a UnaryExpr), and the out-of-range guard lives in
    // sema's literal type-check (§5), not here.
    if (auto* il = dynamic_cast<const ast::IntLiteralExpr*>(&e))
        return static_cast<long long>(common::parseIntLiteral(il->text));

    // Unary `+ - ~`. (Source parentheses are not their own AST node — the tree
    // shape already encodes grouping.)
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e)) {
        // per §17.14: only a unary op applied to a constant OPERAND is itself
        // a constant expression. A parser error-recovery AST can leave
        // `operand` null (e.g. `const K: int := -;` recovers to
        // `UnaryExpr{op:"-", operand:null}`, #1631) — mirror
        // Resolver::resolveTypesInExpr's `if (ue->operand)` guard so the
        // absent operand declines to fold instead of dereferencing null.
        if (!u->operand) return std::nullopt;
        auto v = foldIntConst(*u->operand, resolveIdent, depth + 1,
                              resolveMemberAccess, typeOfRef, decider);
        if (!v) return std::nullopt;
        if (u->op == "-") {
            // fix #11461 (§6.1 / §17.14, v0.377): unary `-` is checked for
            // overflow, so the negation of a value whose negation has no
            // representable result is an EVALUATION FAULT — "a compile error
            // at the constant expression, never a deferred runtime fault". The
            // faulting expression has no value, so the fold declines and the
            // caller reports it (the typed fold, `ExprTC::checkConstEvalFault`,
            // reports it at the expression).
            //
            // §4.2's boundary carve-out is NOT a fault: the immediate literal
            // operand of unary `-` is read as its negation, so
            // `-9223372036854775808L` denotes `long.MinValue` and
            // `-2147483648` denotes `int.MinValue`. Those magnitudes are not
            // representable as a POSITIVE value, so the host's signed `-` on
            // the folded bit pattern is undefined behaviour; the two's-
            // complement negation in UNSIGNED arithmetic is well defined for
            // every input and yields the very same bits.
            const bool literalOperand = dynamic_cast<
                const ast::IntLiteralExpr*>(u->operand.get()) != nullptr;
            if (!literalOperand &&
                *v == std::numeric_limits<long long>::min())
                return std::nullopt;  // `-long.MinValue` overflows (§6.1)
            return static_cast<long long>(
                0ULL - static_cast<unsigned long long>(*v));
        }
        if (u->op == "+") return *v;
        if (u->op == "~") {
            // fix #11349 (§6.5, v0.376): the complement is taken over the
            // OPERAND's width and signedness — "`~x` is the bitwise
            // complement; for signed types, `~x = -(x + 1)`", and for an
            // UNSIGNED operand the complement within its width. Folding it
            // at the `int` width read `~0u` as `-1`, so a `uint` const's
            // initializer was refused ("value -1 does not fit its declared
            // type") although the expression has the value 4294967295 at
            // run time. With the operand's type known, the complement is
            // computed over that width. A 64-bit unsigned operand keeps the
            // 64-bit fold: its value is the same bit pattern the runtime
            // computes, and the range table admits any 64-bit pattern.
            if (typeOfRef) {
                const auto p = constantExprType(*u->operand, *typeOfRef);
                if (p && intPrimitiveUnsigned(*p)) {
                    const int width = intPrimitiveWidth(*p);
                    if (width > 0 && width < 64) {
                        const unsigned long long mask =
                            (1ULL << width) - 1ULL;
                        const unsigned long long bits =
                            static_cast<unsigned long long>(*v) & mask;
                        return static_cast<long long>(mask - bits);
                    }
                }
            }
            return ~*v;
        }
        return std::nullopt;
    }

    // Binary arithmetic / bitwise (`[BufferSize * 2]byte`, §15.1).
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        // per §17.14: both operands must themselves be constant expressions.
        // A parser error-recovery AST can leave `left` or `right` null (e.g.
        // `const K: int := 1 + ;` recovers to a `BinaryExpr` with a null
        // `right`; `const K: int := * 1;` — `*` is not a valid expression
        // start, so the unary parse returns null without consuming it and
        // the binary loop then reads that unconsumed `*` as the operator,
        // leaving a null `left` — #1631). Mirror
        // Resolver::resolveTypesInExpr's `if (be->left)` / `if (be->right)`
        // guards so a null operand declines to fold instead of dereferencing
        // null.
        if (!b->left || !b->right) return std::nullopt;
        auto l = foldIntConst(*b->left, resolveIdent, depth + 1,
                              resolveMemberAccess, typeOfRef, decider);
        auto r = foldIntConst(*b->right, resolveIdent, depth + 1,
                              resolveMemberAccess, typeOfRef, decider);
        if (!l || !r) return std::nullopt;
        if (b->op == "+") return *l + *r;
        if (b->op == "-") return *l - *r;
        if (b->op == "*") return *l * *r;
        // fix #11461 (§6.1 / §17.14, v0.377): the ONE integer division whose
        // mathematical result is not representable — `long.MinValue / -1` is
        // 2^63 — OVERFLOWS, so it is an evaluation fault: "a compile error at
        // the constant expression, never a deferred runtime fault". The host's
        // signed `/` is undefined behaviour on that pair, and on x86-64 it is
        // an `idiv` that TRAPS: the constant folder used to SIGFPE the
        // compiler, with no diagnostic at all. The faulting expression has no
        // value, so the fold declines and the caller reports it.
        //
        // The narrower widths do not fault HERE: `int.MinValue / -1` is
        // 2^31, which the fold (which computes in the host's `long long`)
        // represents, and the declaration's own range check rejects the value
        // against the declared `int` type — the diagnostic that shape has
        // always had (§6.1 / Appendix C.11).
        if (b->op == "/") {
            if (*r == 0) return std::nullopt;
            if (*r == -1 && *l == std::numeric_limits<long long>::min())
                return std::nullopt;  // the quotient overflows (§6.1)
            return *l / *r;
        }
        // §2 / §22.12 (#1211): `mod` is Bezel's modulo keyword; it maps to
        // the same C++ `%` operation with the same zero-divisor guard.
        //
        // fix #11461 (§6.1, v0.377): `mod`'s mathematical result on the
        // `MinValue / -1` pair is 0, which IS representable, so `mod` does
        // NOT raise there — the runtime's own lowering selects 0 on that one
        // path (codegen's `mod` emits `srem` against a substituted divisor
        // and selects 0, so that `srem` is never the undefined-behaviour
        // pair). The host's signed `%` IS undefined behaviour on that pair
        // (and traps), so the result is computed without it.
        if (b->op == "%" || b->op == "mod") {
            if (*r == 0) return std::nullopt;
            if (*r == -1 && *l == std::numeric_limits<long long>::min())
                return 0;  // the remainder is 0 (§6.1)
            return *l % *r;
        }
        // §6.5 / §17.14 (v0.242, #3045): a shift count outside the left
        // operand's `0 .. width−1` domain is an evaluation FAULT — §17.14:
        // "An evaluation fault — integer or `decimal` overflow, division or
        // `mod` by zero, a shift count outside the §6.5 domain — is a compile
        // error at the constant expression, never a deferred runtime fault:
        // … and `const F := 1 << 64;` are rejected where they are written."
        // A faulting expression has NO value, so decline to fold; the caller
        // reports the specific cause via findConstShiftDomainFault (below).
        //
        // Before v0.242 this MASKED the count (`*r & (leftBits - 1)`), because
        // §6.5 then read "the shift count is reduced modulo the operand's bit
        // width" — the silent-masking rule proposal 0079 retired. `1 << 40`
        // folded to `1 << 8` = 256; it is now a compile error.
        //
        // Width inference returns 0 when the left expr's type is unavailable
        // (e.g. a named-const identifier) — see the fix below.
        // The C++-UB guard stays either way: a shift by >= 64 (or negative) on
        // a `long long` is UB in the host language regardless of the spec.
        if (b->op == "<<" || b->op == ">>") {
            int leftBits = inferIntWidthBitsForShift(*b->left);
            bool leftSigned = inferIntSignednessForShift(*b->left);
            // fix #11464 (§6.5, v0.377): the left operand's WIDTH is the
            // authority for both the count's domain and the result — "A
            // shift's result type is the type of its left operand. … Within
            // the domain, bits shifted beyond the left operand's width are
            // discarded silently". The AST-shape width helper reads a
            // LITERAL's width; a named constant has no literal shape, so the
            // helper answered 0 ("unknown") and the fold kept its 64-bit
            // value: `const X: int := 1; const R: int := X << 31;` folded to
            // 2147483648 and the declaration's range check refused it, while
            // the literal twin `1 << 31` folded to int.MinValue and was
            // accepted — two spellings of ONE expression disagreeing, and the
            // refused one is the one the rule requires. The reference's own
            // TYPE answers the width (and the signedness), through the
            // `typeOfRef` channel fix #11349 opened for the complement.
            if (leftBits <= 0 && typeOfRef) {
                const auto p = constantExprType(*b->left, *typeOfRef);
                if (p) {
                    const int width = intPrimitiveWidth(*p);
                    if (width > 0) {
                        leftBits = width;
                        leftSigned = !intPrimitiveUnsigned(*p);
                    }
                }
            }
            if (leftBits > 0 && (*r < 0 || *r >= leftBits)) return std::nullopt;
            if (*r < 0 || *r >= 64) return std::nullopt;
            // fix #3078 (§6.5 / §17.14, v0.247): the fold computes in `long
            // long`, but §6.5 says a shift's RESULT is truncated to the LEFT
            // operand's width. Without this re-truncation `1 << 31` folds to
            // 2147483648 (which exceeds `Int`'s max), so the destination
            // range check at the const declaration reports the representable
            // value -2147483648 as a non-fit. Truncate here so the fold's
            // result is what the destination type will actually hold.
            //
            // fix #11464 (§6.5, v0.377): the shift itself is computed in the
            // left operand's WIDTH, not in the host's 64-bit `long long`. The
            // host's signed `<<` overflows on a left operand whose top bit is
            // set — undefined behaviour, and on x86-64 the value it leaves
            // behind is the WRONG bit pattern (`-1L << 1` yielded
            // long.MinValue, where the operation keeps -2). The unsigned
            // shift keeps every bit the operation keeps, and the width's
            // sign is restored by the truncation below. A right shift is
            // arithmetic for a signed left operand and logical for an
            // unsigned one — §6.5's "the bits shifted in are zeros" for the
            // unsigned type.
            const unsigned long long ul =
                static_cast<unsigned long long>(*l);
            const unsigned long long ur =
                static_cast<unsigned long long>(*r);
            long long raw;
            if (b->op == "<<") {
                raw = static_cast<long long>(ul << ur);
            } else if (leftSigned) {
                raw = *l >> *r;
            } else {
                raw = static_cast<long long>(ul >> ur);
            }
            return truncateShiftFoldToLeftWidth(raw, leftBits, leftSigned);
        }
        if (b->op == "&") return *l & *r;
        if (b->op == "|") return *l | *r;
        if (b->op == "^") return *l ^ *r;
        return std::nullopt;
    }

    // A bare identifier naming a `const`. The caller's resolver maps it to a
    // value (and threads `depth` back through foldIntConst when the const's
    // initializer is itself an expression).
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
        return resolveIdent(id->name, depth);
    }

    // fix #11445 (§17.14 / §20, v0.377): the `if` expression `(if c then a
    // else b)` is a constant expression — §17.14's list: "the `if` expression
    // `(if c then a else b)` (§20) whose condition and both branches are
    // constant expressions" — so the folder follows it.
    //
    // §20's Evaluation decides WHICH branch: "Conditions are evaluated in
    // textual order; the first `true` condition selects its branch, the `else`
    // branch is selected when none holds, and only the selected branch is
    // evaluated." §17.14's Evaluation adds the compile-time consequence:
    // "§20's and the boolean operators' short-circuiting (an operand that
    // would not be evaluated at run time is not evaluated at compile time and
    // contributes no fault)".
    //
    // So the fold takes the SELECTED branch's value, and the untaken branch
    // contributes neither a value nor a fault. An `elif` chain needs no
    // special case: the `else` branch of a chain link is the next link, an
    // `if` expression itself, so the recursion walks it.
    //
    // The DECISION is not made here: `decider` is the TYPED folder's
    // (`ExprTC::foldBoolConstTC`), so this folder and the sibling fault probe
    // agree on the branch (see `ConstIfDecider`). A caller with no typed
    // folder passes none, and the expression has no value here — the
    // historical behaviour.
    //
    // BEFORE THIS, the `if` expression was not folded at all: the folder
    // declined it, so a `const` initialized with one had NO compile-time
    // value — its inline-array size did not fold (the size stayed -1 and
    // codegen emitted MALFORMED IR, "Invalid indices for GEP pointer
    // type!"), and §5.1's constant narrowing refused the reference.
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        if (!c->condition || !c->thenValue || !c->elseValue)
            return std::nullopt;
        if (!decider) return std::nullopt;  // no typed folder: no decision
        const std::optional<bool> cond = (*decider)(*c->condition, depth + 1);
        if (!cond) return std::nullopt;
        const ast::Expr& selected = *cond ? *c->thenValue : *c->elseValue;
        return foldIntConst(selected, resolveIdent, depth + 1,
                            resolveMemberAccess, typeOfRef, decider);
    }

    // fix #5402 (§10.2, v0.315): a qualified enum-constant reference `E.A`
    // in an enum value initializer. The caller-supplied `resolveMemberAccess`
    // callback resolves the base expression to the enum type and looks up the
    // member; if the member is an earlier sibling, the callback returns its
    // underlying value. On self/forward reference it returns nullopt and sets
    // `errorSeen = true` so the caller can report the error.
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
        if (resolveMemberAccess) {
            bool errorSeen = false;
            if (auto v = resolveMemberAccess(*ma->target, ma->member, errorSeen)) {
                return v;
            }
            if (errorSeen) return std::nullopt;  // error already reported
        }
        // Not a qualifier reference (or no callback): not foldable.
        return std::nullopt;
    }

    return std::nullopt;
}

// per §17.14 (v0.184, #1688): shared range table for every integer-family
// PrimitiveType — moved here from TypeResolution_Checks.cpp's checkTypeConsts
// (originally #958) so class-level AND local `const` overflow checks agree on
// exactly one definition of "fits". Long/ULong admit any 64-bit pattern: the
// literal/fold path already bounds a folded value to 64 bits, so there is no
// narrower range to check.
bool fitsConstIntRange(long long v, PrimitiveType p) {
    using P = PrimitiveType;
    switch (p) {
        case P::Byte:   return v >= 0 && v <= 255;
        case P::SByte:  return v >= -128 && v <= 127;
        case P::Short:  return v >= -32768 && v <= 32767;
        case P::UShort: return v >= 0 && v <= 65535;
        case P::Int:    return v >= -2147483648LL && v <= 2147483647LL;
        case P::UInt:   return v >= 0 && v <= 4294967295LL;
        default:        return true;  // Long / ULong: any 64-bit pattern fits
    }
}

// per §17.14 (v0.184, #1688): moved here from TypeResolution_Checks.cpp's
// file-local containsConstDivByZero (originally #1211) so the same walk backs
// both the class-level and the local `const` div/mod-by-zero diagnostic.
// Only meaningful once the caller has confirmed `e` is structurally a
// constant expression — this walk is purely a division/modulo-by-zero probe,
// not a general "is this constant" check.
bool containsConstDivByZero(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth,
    const ConstRefTypeResolver* typeOfRef,
    const ConstIfDecider* decider) {
    if (depth > 64) return false;  // cyclic / runaway const reference
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (!b->left || !b->right) return false;
        if (b->op == "/" || b->op == "mod") {
            // fix #11348 (§6.3 / §6.4 / §17.14, v0.376): an evaluation fault
            // is a division by zero at an INTEGER or `decimal` type. §6.3
            // gives a binary-float division NO division fault — "Division by
            // zero produces `±Infinity` or `NaN`. No exception is raised" —
            // so a `float`/`double` divisor is never reported here; the
            // constant folds to `Infinity`/`NaN` as at run time. A `decimal`
            // divisor is left to the TYPED fold (§6.4's
            // `DivideByZeroException`), which knows the divisor's exact
            // value and reports the §17.14 fault at the constant
            // expression; guessing here would be a second, weaker verdict.
            bool report = true;
            if (typeOfRef) {
                const auto dt = constantExprType(*b->right, *typeOfRef);
                if (dt && (*dt == PrimitiveType::Float ||
                           *dt == PrimitiveType::Double ||
                           *dt == PrimitiveType::Decimal))
                    report = false;
            }
            if (report) {
                auto r = foldIntConst(*b->right, resolveIdent, depth + 1,
                                      nullptr, typeOfRef, decider);
                // §17.14 (v0.184, #1688): a division/modulo-by-zero in a const
                // initializer is a compile error. When `foldIntConst` returns a
                // value, check if it is zero. When it returns nullopt (the
                // divisor's value cannot be folded — e.g. a forward reference, an
                // imported const, or a non-integer const), we cannot prove the
                // divisor is non-zero at compile time, so we conservatively report
                // division-by-zero rather than silently accepting the const.
                if (!r || *r == 0) return true;
            }
        }
        // An operand that short-circuiting skips contributes no fault (§17.14).
        if (decider && (b->op == "and" || b->op == "or")) {
            const std::optional<bool> left = (*decider)(*b->left, depth + 1);
            if (left && *left == (b->op == "or"))
                return containsConstDivByZero(*b->left, resolveIdent, depth + 1,
                                             typeOfRef, decider);
        }
        return containsConstDivByZero(*b->left, resolveIdent, depth + 1,
                                     typeOfRef, decider) ||
               containsConstDivByZero(*b->right, resolveIdent, depth + 1,
                                     typeOfRef, decider);
    }
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e))
        return u->operand &&
               containsConstDivByZero(*u->operand, resolveIdent, depth + 1,
                                      typeOfRef, decider);
    // fix #11445 (§17.14 / §20, v0.377): the `if` expression.
    //
    // §20's Evaluation: "Conditions are evaluated in textual order; the first
    // `true` condition selects its branch, the `else` branch is selected when
    // none holds, and only the selected branch is evaluated." §17.14's
    // Evaluation: "§20's and the boolean operators' short-circuiting (an
    // operand that would not be evaluated at run time is not evaluated at
    // compile time and contributes no fault)".
    //
    // So the probe follows the SELECTED branch: the untaken branch's fault
    // is not a fault of the constant expression, because the constant
    // expression never evaluates it. The CONDITION is evaluated, so its own
    // fault counts.
    //
    // The DECISION is not made here: `decider` is the TYPED folder's
    // (`ExprTC::foldBoolConstTC`), the same folder that decides the branch
    // the value fold takes (see `ConstIfDecider`) — one rule, one decision,
    // so the value and the fault can never disagree about which branch the
    // compile-time evaluation follows.
    //
    // A caller with no typed folder (the type-resolution sites, which run
    // BEFORE the expression pass) passes none, and the probe keeps the
    // historical behaviour: it does not look into an `if` expression's
    // branches at all, so no branch's fault is charged to the expression.
    //
    // MEASURED (fix #11445, v0.377): `const C: int := (if true then 5 / 0
    // else 1);` compiled clean and died at RUN time with
    // "Unhandled exception: System.DivideByZeroException" (exit 70), while
    // the same initializer WITHOUT the `if` was refused at compile time
    // ("const `C` initializer contains a division or modulo by zero …").
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        if (!c->condition || !c->thenValue || !c->elseValue) return false;
        // The condition is EVALUATED — its fault is the expression's fault.
        if (containsConstDivByZero(*c->condition, resolveIdent, depth + 1,
                                   typeOfRef, decider))
            return true;
        if (!decider) return false;  // no typed folder: no branch is selected
        const std::optional<bool> cond = (*decider)(*c->condition, depth + 1);
        if (!cond) return false;     // undecided: no branch is selected
        return containsConstDivByZero(*cond ? *c->thenValue : *c->elseValue,
                                      resolveIdent, depth + 1, typeOfRef,
                                      decider);
    }
    return false;
}

// fix #11461 (§6.1 / §17.14, v0.377): the sibling of containsConstDivByZero
// for the ONE integer division whose quotient is not representable —
// `long.MinValue / -1` is 2^63, which no 64-bit type holds. §6.1: "An
// operation whose mathematical result is not representable in the result type
// raises OverflowException" — and at compile time that fault is the compile
// error §17.14 names, reported AT the constant expression.
//
// The `mod` spelling is NOT a fault on that pair: its mathematical result is
// 0, which IS representable, so the walk reports the division only.
//
// `resolveIdent` must be the SAME resolver passed to the sibling
// `foldIntConst` call, so both walks see consistent const values.
bool containsConstDivOverflow(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth,
    const ConstRefTypeResolver* typeOfRef) {
    if (depth > 64) return false;  // cyclic / runaway const reference
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (!b->left || !b->right) return false;
        if (b->op == "/") {
            const auto l = foldIntConst(*b->left, resolveIdent, depth + 1,
                                        nullptr, typeOfRef);
            const auto r = foldIntConst(*b->right, resolveIdent, depth + 1,
                                        nullptr, typeOfRef);
            if (l && r && *l == std::numeric_limits<long long>::min() &&
                *r == -1)
                return true;
        }
        return containsConstDivOverflow(*b->left, resolveIdent, depth + 1,
                                        typeOfRef) ||
               containsConstDivOverflow(*b->right, resolveIdent, depth + 1,
                                        typeOfRef);
    }
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e))
        return u->operand &&
               containsConstDivOverflow(*u->operand, resolveIdent, depth + 1,
                                        typeOfRef);
    return false;
}

// fix #11461 (§6.1 / §17.14, v0.377): the ONE diagnostic text for the
// division-overflow fault, shared by the sites that report it — the
// inline-array size, in the resolver (a member/module const's size) and in
// ExprTC (a local const's size, which the resolver could not fold because
// the local was not bound yet). One spelling of one decision.
std::string constDivOverflowFaultText() {
    return "the division's quotient is not representable — the most negative "
           "`long` value divided by `-1` is 2^63 — and a constant expression "
           "that faults is a compile error at the constant expression "
           "(§6.1 / §17.14)";
}

// per §6.5 (v0.242, #3045). The eight integer-family primitives are the only
// ones with a shift domain; every other primitive is rejected by §6.5's own
// operand-kind rule ("not valid on `bool`, `char`, or floating-point types").
int shiftCountDomainWidth(PrimitiveType p) {
    using P = PrimitiveType;
    switch (p) {
        case P::Byte:  case P::SByte:  return 8;
        case P::Short: case P::UShort: return 16;
        case P::Int:   case P::UInt:   return 32;
        case P::Long:  case P::ULong:  return 64;
        default:                       return 0;
    }
}

// per §6.5 / §17.14 (v0.242, #3045): the sibling of containsConstDivByZero for
// the shift-domain fault. Structurally identical walk — only meaningful once
// the caller has confirmed `e` is structurally a constant expression; this is
// a fault probe, not an "is this constant" check.
//
// fix #6429 (§6.5, §17.14, v0.338): this walk used to stop at depth > 64 and
// return `none` — indistinguishable from "I looked and found no fault" — so a
// shift-domain violation nested 65 or more expression-level hops deep was
// never reported: the program compiled, ran and exited 0. §6.5 states the
// shift-count domain rule with no depth qualifier ("A count outside the domain
// is a fault: a compile error when the count is a compile-time constant") and
// §17.14 quotes the same rule for constant-evaluation faults. The cap was a
// bound on this compiler rather than on this language, and everything past it
// was silently accepted unverified.
//
// The bound is REMOVED, not raised. A larger literal leaves the same hole one
// constant higher, and a cap that DIAGNOSED the program as too deeply nested
// would reject a program §6.5/§17.14 admits (no depth limit is stated in
// either section), for a reason the spec nowhere lists — that is a spec ruling,
// not an implementation fix.
//
// What replaces the cap is a CYCLE guard: the walk recurses through the
// expression tree, not through declaration nesting (contrast
// `containsConstDivByZero` whose `depth > 64` cap remains — it recurses through
// const INITIALIZER expressions, which are bounded by the parser's own
// expression-depth limit). A well-formed expression cannot contain itself as a
// sub-expression, so `onChain` never fires on any program this probe accepts. It
// exists so a malformed AST (e.g. from a future parser error-recovery path that
// leaves a cyclic expression) terminates instead of recursing until stack
// exhaustion. That termination rejects nothing that a well-formed program can
// spell.
ConstShiftDomainFault findConstShiftDomainFault(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent) {
    std::unordered_set<const ast::Expr*> onChain;  // cycle guard: per-path
    std::function<ConstShiftDomainFault(const ast::Expr&)> visit =
        [&](const ast::Expr& expr) -> ConstShiftDomainFault {
            ConstShiftDomainFault none;
            if (!onChain.insert(&expr).second) return none;  // cycle guard
            // The AST is strictly tree-shaped (unique_ptr children, no shared
            // nodes — Node.hpp: "keep the hierarchy strictly tree-shaped"), so
            // onChain fires only on a malformed self-referential AST, never on
            // any well-formed program.  Erase on the way out so the guard is
            // per enclosing path: a node reached by two different paths is
            // visited on each path, exactly as the original depth-limited walk.
            auto eraseOnReturn = [&]() { onChain.erase(&expr); };
            if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&expr)) {
                if (!b->left || !b->right) {
                    eraseOnReturn();
                    return none;  // null guard
                }
                if (b->op == "<<" || b->op == ">>") {
                    int leftBits = inferIntWidthBitsForShift(*b->left);
                    if (leftBits > 0) {
                        if (auto r = foldIntConst(*b->right, resolveIdent)) {
                            if (*r < 0 || *r >= leftBits) {
                                eraseOnReturn();
                                ConstShiftDomainFault f;
                                f.found = true;
                                f.leftShift = (b->op == "<<");
                                f.count = *r;
                                f.width = leftBits;
                                return f;
                            }
                        }
                    }
                }
                auto lf = visit(*b->left);
                if (lf.found) {
                    eraseOnReturn();
                    return lf;
                }
                auto rf = visit(*b->right);
                eraseOnReturn();
                return rf;
            }
            if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&expr)) {
                if (!u->operand) {
                    eraseOnReturn();
                    return none;
                }
                auto uf = visit(*u->operand);
                eraseOnReturn();
                return uf;
            }
            // A bare identifier naming a `const` whose own initializer carries the
            // fault: `const SZ: int := 1 << 40; var a: [SZ]int;` — the fold recurses
            // into the initializer, so the probe must too. `resolveIdent` returns only
            // a VALUE, so the initializer expression is not reachable from here; the
            // declaration site reports its own fault (every const initializer is
            // checked where it is written, §17.14), which is where the diagnostic
            // belongs.
            eraseOnReturn();
            return none;
        };
    return visit(e);
}

// fix #3879 (§22.12, v0.294): see ConstFold.hpp for the rule this states and
// why it is shared between the explicit- and inferred-type admission points.
bool isAdmissibleClassConstType(const TypeRef& rt) {
    return rt.kind == TypeRef::Kind::Primitive &&
           rt.primitive != PrimitiveType::Object && !rt.nullable;
}

}  // namespace bezel::sema
