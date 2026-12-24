#pragma once

// The ONE writer and reader of a constant's metadata text (§2.8.2, §17.14,
// §22.5, §22.12).
//
// A constant crosses a module boundary as text: the literal as written, or the
// finished VALUE of any other constant expression
// (`ModuleMetadataBuilder::renderConstExpr`, sema::evaluateConstant), never an
// expression: the names in it mean nothing to the importer. The text has its own
// type — the type of the literal (§4.2, §4.3, §4.4) — and reaches the declared
// type by the §5.1 conversions. Sema (the module loader's typed constants, the
// check of an omitted argument) and codegen (the value itself) both read it
// here.
//
// The text is read COMPLETELY or not at all: there is no partial value.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

struct ImportedConstant {
    // The type of the value: `Bool`, `Char`, an integer type, `Float`,
    // `Double`, `Decimal` or `String`. `None` is `null`.
    PrimitiveType type = PrimitiveType::None;
    // Integer types, `Char` and `Bool` (0 / 1): sign and magnitude, so the
    // whole of `long` and of `ulong` is representable.
    bool negative = false;
    std::uint64_t magnitude = 0;
    double binary = 0.0;                        // `Float`, `Double`
    std::array<std::uint32_t, 4> decimal{};     // `Decimal`: `bz_decimal_t`
    std::string literal;                        // `String`: the lexeme

    bool isNull() const { return type == PrimitiveType::None; }
    // The two's-complement pattern of an integer value.
    std::uint64_t bits() const { return negative ? ~magnitude + 1u : magnitude; }
    // The value of an integer, a `char` or a `bool`.
    __int128 integer() const {
        const auto value = static_cast<__int128>(magnitude);
        return negative ? -value : value;
    }
    // An integer value; `value` is within `long` or `ulong`.
    static ImportedConstant ofInteger(PrimitiveType type, __int128 value);
};

// The value `text` denotes, at the literal's own type; nullopt unless the whole
// text is one literal with an optional sign, or a §6.3 value that no literal
// spells (`double.NaN`, `float.PositiveInfinity`).
std::optional<ImportedConstant> readImportedConstant(std::string_view text);

// The text that readImportedConstant reads as `value`.
std::string importedConstantText(const ImportedConstant& value);

// `value` converted to `target` by §5.1 (constant narrowing included); nullopt
// when there is no such implicit conversion.
std::optional<ImportedConstant> convertConstant(ImportedConstant value,
                                                PrimitiveType target);

// `text` read and converted to `target`; nullopt when either is impossible.
std::optional<ImportedConstant> importedConstantAt(std::string_view text,
                                                   PrimitiveType target);

// The enum constant that `text` (`Color.Green`) names, when `target` is that
// enum or its nullable form; else null.
const EnumConstantSymbol* importedEnumConstant(std::string_view text,
                                               const TypeRef* target);

}  // namespace bezel::sema
