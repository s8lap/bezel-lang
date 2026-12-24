#include "sema/ImportedConstant.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

#include "common/CharLiteral.hpp"
#include "common/IntLiteral.hpp"
#include "common/StringLiteral.hpp"
#include "lexer/Lexer.hpp"
#include "support/Diagnostic.hpp"

// The runtime's decimal operations: the ones the compiled program runs.
extern "C" void bz_decimal_parse_cstr(const char* s, void* out,
                                      void* ove_vtable, void* fe_vtable);
extern "C" void bz_decimal_from_uint64(std::uint64_t v, void* out);
extern "C" void bz_decimal_neg(const void* a, void* out);
extern "C" void** bz_exc_addr();

namespace bezel::sema {
namespace {

using P = PrimitiveType;

// The bounds of an integer type; nullopt for every other type.
struct IntegerRange {
    std::uint64_t belowZero;  // the magnitude of the minimum
    std::uint64_t max;
};
std::optional<IntegerRange> integerRange(P type) {
    switch (type) {
        case P::SByte:  return IntegerRange{0x80u, 0x7Fu};
        case P::Byte:   return IntegerRange{0, 0xFFu};
        case P::Short:  return IntegerRange{0x8000u, 0x7FFFu};
        case P::UShort: return IntegerRange{0, 0xFFFFu};
        case P::Int:    return IntegerRange{0x80000000u, 0x7FFFFFFFu};
        case P::UInt:   return IntegerRange{0, 0xFFFFFFFFu};
        case P::Long:
            return IntegerRange{std::uint64_t{1} << 63,
                                std::numeric_limits<std::int64_t>::max()};
        case P::ULong:
            return IntegerRange{0, std::numeric_limits<std::uint64_t>::max()};
        default:        return std::nullopt;
    }
}

bool fits(const ImportedConstant& value, P type) {
    const auto range = integerRange(type);
    return range && value.magnitude <=
                        (value.negative ? range->belowZero : range->max);
}

// §4.2: the type of an integer literal. A folded value has no suffix, so one
// beyond `int` is of the narrowest wider type that holds it.
P integerLiteralType(std::string_view lexeme, const ImportedConstant& value) {
    const bool isLong = lexeme.find_first_of("lL") != std::string_view::npos;
    const bool isUnsigned = lexeme.find_first_of("uU") != std::string_view::npos;
    if (isLong && isUnsigned) return P::ULong;
    if (isLong) return P::Long;
    if (isUnsigned) return P::UInt;
    if (fits(value, P::Int)) return P::Int;
    return fits(value, P::Long) ? P::Long : P::ULong;
}

// §4.4: null when the runtime's parser faults.
bool parseDecimal(const std::string& digits, std::array<std::uint32_t, 4>& out) {
    // A fault is a store into the pending-exception slot, made only for a
    // non-null vtable.
    unsigned char vtable = 0;
    void** pending = bz_exc_addr();
    void* saved = *pending;
    *pending = nullptr;
    bz_decimal_parse_cstr(digits.c_str(), out.data(), &vtable, &vtable);
    const bool faulted = *pending != nullptr;
    std::free(*pending);
    *pending = saved;
    return !faulted;
}

void negateDecimal(std::array<std::uint32_t, 4>& value) {
    std::array<std::uint32_t, 4> negated{};
    bz_decimal_neg(value.data(), negated.data());
    value = negated;
}

// §4.3, §4.4: a floating-point literal is rounded once, to its own type.
bool readFloatLiteral(std::string_view lexeme, bool negative,
                      ImportedConstant& out) {
    const char suffix = lexeme.back();
    out.type = suffix == 'f' || suffix == 'F'   ? P::Float
               : suffix == 'm' || suffix == 'M' ? P::Decimal
                                                : P::Double;
    if (out.type != P::Double) lexeme.remove_suffix(1);
    std::string digits;
    for (char c : lexeme)
        if (c != '_') digits.push_back(c);
    if (out.type == P::Decimal) {
        if (!parseDecimal(digits, out.decimal)) return false;
        if (negative) negateDecimal(out.decimal);
        return true;
    }
    out.binary = out.type == P::Float ? std::strtof(digits.c_str(), nullptr)
                                      : std::strtod(digits.c_str(), nullptr);
    if (negative) out.binary = -out.binary;
    return std::isfinite(out.binary);
}

// §6.3: the values that no literal spells, by their stdlib §9.2 names.
struct NonFinite {
    std::string_view text;
    P type;
    double value;
};
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr NonFinite kNonFinite[] = {
    {"double.PositiveInfinity", P::Double, kInfinity},
    {"double.NegativeInfinity", P::Double, -kInfinity},
    {"double.NaN", P::Double, kNaN},
    {"float.PositiveInfinity", P::Float, kInfinity},
    {"float.NegativeInfinity", P::Float, -kInfinity},
    {"float.NaN", P::Float, kNaN},
};

std::string floatText(double value, P type) {
    for (const NonFinite& n : kNonFinite)
        if (n.type == type &&
            (n.value == value || (std::isnan(n.value) && std::isnan(value))))
            return std::string(n.text);
    // The digits that identify a value of the type.
    char digits[40];
    std::snprintf(digits, sizeof digits, type == P::Float ? "%.9g" : "%.17g",
                  value);
    std::string text = digits;
    if (type == P::Float) return text + "f";
    if (text.find_first_of(".e") == std::string::npos) text += ".0";
    return text;
}

// §4.4: every digit, with the value's own scale (`1.50m`).
std::string decimalText(const std::array<std::uint32_t, 4>& value) {
    auto mantissa = (static_cast<unsigned __int128>(value[2]) << 64) |
                    (static_cast<unsigned __int128>(value[1]) << 32) | value[0];
    const std::size_t scale = (value[3] >> 16) & 0xFFu;
    std::string reversed;
    while (mantissa != 0 || reversed.size() <= scale) {
        if (scale != 0 && reversed.size() == scale) reversed.push_back('.');
        reversed.push_back(static_cast<char>('0' + static_cast<int>(mantissa % 10)));
        mantissa /= 10;
    }
    if ((value[3] >> 31) != 0) reversed.push_back('-');
    return std::string(reversed.rbegin(), reversed.rend()) + "m";
}

std::string charText(std::uint32_t codePoint) {
    std::string text = common::encodeStringLiteral({codePoint});
    if (codePoint == '\'') return "'\\''";
    text.front() = text.back() = '\'';
    return text;
}

}  // namespace

ImportedConstant ImportedConstant::ofInteger(PrimitiveType type,
                                             __int128 value) {
    ImportedConstant out;
    out.type = type;
    out.negative = value < 0;
    out.magnitude = static_cast<std::uint64_t>(value < 0 ? -value : value);
    return out;
}

std::string importedConstantText(const ImportedConstant& value) {
    switch (value.type) {
        case P::None:    return "null";
        case P::Bool:    return value.magnitude != 0 ? "true" : "false";
        case P::Char:
            return charText(static_cast<std::uint32_t>(value.magnitude));
        case P::String:  return value.literal;
        case P::Float:
        case P::Double:  return floatText(value.binary, value.type);
        case P::Decimal: return decimalText(value.decimal);
        default:
            return (value.negative ? "-" : "") + std::to_string(value.magnitude);
    }
}

std::optional<ImportedConstant> readImportedConstant(std::string_view text) {
    ImportedConstant out;
    if (text == "null") return out;
    for (const NonFinite& n : kNonFinite)
        if (text == n.text) {
            out.type = n.type;
            out.binary = n.value;
            return out;
        }
    if (text == "true" || text == "false") {
        out.type = P::Bool;
        out.magnitude = text == "true" ? 1 : 0;
        return out;
    }
    const bool hasSign = !text.empty() && (text[0] == '-' || text[0] == '+');
    const bool negative = hasSign && text[0] == '-';
    if (hasSign) text.remove_prefix(1);

    DiagnosticEngine diagnostics;
    const Token token = Lexer(text, diagnostics).next();
    if (diagnostics.hasErrors() || token.text.size() != text.size())
        return std::nullopt;
    switch (token.kind) {
        case TokenKind::IntLiteral:
            out.magnitude =
                static_cast<std::uint64_t>(common::parseIntLiteral(text));
            out.negative = negative && out.magnitude != 0;
            out.type = integerLiteralType(text, out);
            return out;
        case TokenKind::FloatLiteral:
            if (!readFloatLiteral(text, negative, out)) return std::nullopt;
            return out;
        case TokenKind::CharLiteral:
            if (hasSign) return std::nullopt;
            out.type = P::Char;
            out.magnitude =
                static_cast<std::uint64_t>(common::parseCharLiteral(text));
            return out;
        case TokenKind::StringLiteral:
        case TokenKind::VerbatimStringLiteral:
            if (hasSign) return std::nullopt;
            out.type = P::String;
            out.literal = text;
            return out;
        default:
            return std::nullopt;
    }
}

std::optional<ImportedConstant> importedConstantAt(std::string_view text,
                                                   PrimitiveType target) {
    auto value = readImportedConstant(text);
    if (!value) return std::nullopt;
    return convertConstant(std::move(*value), target);
}

std::optional<ImportedConstant> convertConstant(ImportedConstant value,
                                                PrimitiveType target) {
    if (value.isNull()) return std::nullopt;
    const P source = value.type;
    if (source == target) return value;
    value.type = target;
    if (source == P::Float && target == P::Double) return value;
    if (source != P::Char && !integerRange(source)) return std::nullopt;
    if (integerRange(target)) {
        // §5.1: an integer constant converts by value; `char` by the table.
        if (source == P::Char && target != P::Int && target != P::UInt &&
            target != P::Long && target != P::ULong)
            return std::nullopt;
        if (!fits(value, target)) return std::nullopt;
        return value;
    }
    switch (target) {
        case P::Float:
            value.binary = static_cast<float>(value.magnitude);
            if (value.negative) value.binary = -value.binary;
            return value;
        case P::Double:
            value.binary = static_cast<double>(value.magnitude);
            if (value.negative) value.binary = -value.binary;
            return value;
        case P::Decimal:
            bz_decimal_from_uint64(value.magnitude, value.decimal.data());
            if (value.negative) negateDecimal(value.decimal);
            return value;
        default:
            return std::nullopt;
    }
}

const EnumConstantSymbol* importedEnumConstant(std::string_view text,
                                               const TypeRef* target) {
    if (!target || target->kind != TypeRef::Kind::Named || !target->declaration ||
        target->declaration->kind != ast::TypeDeclKind::Enum)
        return nullptr;
    const std::string_view type = target->declaration->name;
    if (text.size() <= type.size() + 1 || text.substr(0, type.size()) != type ||
        text[type.size()] != '.')
        return nullptr;
    const std::string_view member = text.substr(type.size() + 1);
    for (const Symbol* m : target->declaration->members)
        if (m->name == member)
            return dynamic_cast<const EnumConstantSymbol*>(m);
    return nullptr;
}

}  // namespace bezel::sema
