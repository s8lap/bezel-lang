#pragma once

// §32.5 / §32.6 (v0.376): the FFI-boundary BUFFER types — `CString`
// (stdlib §10.1), `WString` (stdlib §10.2) and `RawBytes` (stdlib §10.3).
//
// WHY THIS READER IS SHARED. §32.6: "CString, WString, and RawBytes are
// FFI-boundary types. They cannot be constructed or manipulated directly in
// ordinary Bezel code; the standard library provides explicit conversion
// functions." §5.1's implicit-conversion table is CLOSED and lists no row
// from `string` (or from any other type) to one of them; §32.5 names the
// honest spelling at the boundary — "Not allowed: Bezel `string` (use
// `CString` or `WString`)" — and stdlib §10.1–§10.3 give the conversion
// functions (`CString.From(s)`, `WString.From(s)`, `RawBytes.From(bytes)`).
//
// TWO sites must ask the SAME question — "does this TypeRef name an
// FFI-boundary buffer?" — and must not disagree:
//
//   * the §5.1 conversion check (`ExprTC::checkAssignable`), which every
//     conversion site runs (a local initializer, an argument, a field store,
//     a return, a function-value call site, ...); and
//   * the `extern` CALL SITE's §32.10 argument check — "Arguments passed to
//     an `extern` method are of the declared types" — which no ordinary
//     `checkArgsAgainstParams` run reaches, because an extern callee is not
//     a method callee.
//
// THE TWO SHAPES. A built-in with no user `TypeDecl` reaches a program in
// TWO TypeRef shapes (the #9272 note in ExprTypecheck.cpp names them):
//
//   (a) the ANNOTATION shape — `c: CString` on a parameter, a field or a
//       local — carries `declaration == nullptr` and only the AST head name
//       (TypeResolution_Names.cpp: the §10 names resolve to a null-declaration
//       Named ref); and
//   (b) the FACTORY shape — `CString.From(s)` — carries
//       `declaration == builtinClassSym("CString")`.
//
// A USER type named `CString` is NOT the built-in: §2.3 makes every
// always-available name shadowable, and `isUserDeclaredTypeSym`
// (sema/Symbol.hpp) is the house discriminator for that (#5272's rule).

#include <string_view>

#include "common/BuiltinRegistry.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// §32.5 / §32.6: the FFI-boundary BUFFER head `t` names, or "" when `t`
// names none of them (a primitive, a user type, a type parameter, a
// function type, ...).
inline std::string_view ffiBufferHead(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return {};
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return {};
        return t->declaration->name;
    }
    return t->headName();
}

// §32.5 / §32.6: does `t` name an FFI-boundary BUFFER type?
inline bool isFfiBufferType(const TypeRef* t) {
    return common::isFfiBufferBuiltinName(ffiBufferHead(t));
}

// §32.6 / stdlib §10.1–§10.3: the standard library's EXPLICIT conversion
// function that builds one FFI-boundary buffer from ordinary Bezel data —
// the spelling a diagnostic offers in place of the implicit conversion the
// closed §5.1 table does not list.
//
//   * `CString.From(s: string): owned CString`   (stdlib §10.1)
//   * `WString.From(s: string): owned WString`   (stdlib §10.2)
//   * `RawBytes.From(buffer: Array<byte>): owned RawBytes` (stdlib §10.3)
inline const char* ffiBufferConversionSpelling(std::string_view head) {
    if (head == "CString") return "CString.From(s)";
    if (head == "WString") return "WString.From(s)";
    if (head == "RawBytes") return "RawBytes.From(bytes)";
    return "";
}

}  // namespace bezel::sema
