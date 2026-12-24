#pragma once

#include <array>
#include <cstdint>

namespace llvm {
class Constant;
class LLVMContext;
class StructType;
}  // namespace llvm

namespace bezel::codegen {

// Memory layouts that generated code shares with the C runtime. A change here
// needs the same change in src/runtime/.

// Byte offsets in a built-in exception object (§31.4). Every built-in exception
// has this one layout, zero-filled at allocation, so a getter of the base
// `Exception` reads a valid slot in any of them. A user class that derives from
// a built-in exception starts with the same header (`classStruct`), disposed
// flag included. The layout grows at its end; a slot never moves.
inline constexpr std::int64_t kExcObjSize = 72;
// bz_string*; null means "".
inline constexpr std::int64_t kExcMsgOffset = 8;
// InnerException, set by TypeInitializationException only (§22.13).
inline constexpr std::int64_t kExcInnerOffset = 16;
// CauseChain: bz_array_t* of ExceptionInfo; null means empty.
inline constexpr std::int64_t kExcCauseOffset = 24;
// ParamName of an ArgumentException: bz_string* or null.
inline constexpr std::int64_t kExcParamOffset = 32;
// SupersededChain (§31.2): bz_array_t* of ExceptionInfo, filled by the runtime.
inline constexpr std::int64_t kExcSupersededOffset = 40;
// Fault location of a SerializationException (stdlib §2.15), encoded so that
// zero means null: Offset + 1 as an i64, the 1-based Line and Column as i32.
inline constexpr std::int64_t kExcSerOffsetOffset = 48;
inline constexpr std::int64_t kExcSerLineOffset = 56;
inline constexpr std::int64_t kExcSerColumnOffset = 60;
// The disposed flag, an i8 (§28.2).
inline constexpr std::int64_t kExcDisposedOffset = 64;

// The `kind` field of a closure cell: which equality rule the function value
// obeys (§27.7.1). The values are the runtime's BZ_FVK_* constants.
enum FnValKind : std::int64_t {
    // A lambda, or a reference with a record, enum or primitive receiver:
    // equal only to itself.
    FVK_REF_IDENTITY = 0,
    // A method or property reference with a class or interface receiver: equal
    // when function and receiver are the same.
    FVK_FN_PLUS_RECV = 1,
    // A static or unbound extension reference: equal when the function is the
    // same.
    FVK_FN_ONLY = 2,
};

// The LLVM struct types whose layout the runtime knows. Each is created on first
// use. It knows layouts only, not how a value is built or read.
class RuntimeTypes {
public:
    explicit RuntimeTypes(llvm::LLVMContext& context) : context_(context) {}

    // §4.6: { ptr data, i64 length, i8 width, i64 rc }. `length` counts code
    // points and `width` is the bytes of one: 1, 2 or 4. `rc` is the reference
    // count, or a sentinel in a literal, which is never freed.
    llvm::StructType* stringType();

    // §4.4: { i32 lo, i32 mid, i32 hi, i32 flags }. The scale is in bits 16 to
    // 23 of `flags` and the sign in bit 31. Passed to the runtime by pointer.
    llvm::StructType* decimalStructType();
    // The four words in that order, as `bz_decimal_t` holds them.
    llvm::Constant* decimalConstant(const std::array<std::uint32_t, 4>& words);

    // stdlib §2.6: { i64 lo, i64 hi }. Passed to the runtime by pointer.
    llvm::StructType* guidStructType();

    // §9.8: { i64 start, i64 end, i64 step, i8 flags }. An open bound is 0. A
    // negative step descends (§16.4). `flags`: bit 0 end inclusive, bit 1 start
    // open, bit 2 end open.
    llvm::StructType* rangeStructType();

    // §4.14, §4.15: { ptr source, i32 start, i32 length }, for the borrowing and
    // the owning spans. The element type sets the stride only.
    llvm::StructType* arraySpanStructType();

    // stdlib §2.15: { i1 Indented, i32 IndentWidth, i1 AllowTrailingCommas,
    // i1 IgnoreUnknownFields, i32 MaxDepth }.
    llvm::StructType* jsonOptionsStructType();

    // §28.9: the cell of a function value.
    //   0 ptr fn
    //   1 ptr env
    //   2 i64 rc
    //   3 ptr envdtor    disposes the environment; null if nothing to dispose
    //   4 i64 kind       a FnValKind
    //   5 i8  disposed   the §28.2 flag, set and read in checked disposal mode
    //   6 ptr vtable     the shared bz_fnval_vtable
    //   7 ptr signature  descriptor of the type the value was formed at (§12.7)
    // Fields 6 and 7 are the object view: a function value held as `Object` is
    // the address of field 6 (BZ_CLOSURE_OBJVIEW_OFFSET in the runtime).
    llvm::StructType* closureCellType();

private:
    llvm::LLVMContext& context_;
    llvm::StructType* string_ = nullptr;
    llvm::StructType* decimal_ = nullptr;
    llvm::StructType* guid_ = nullptr;
    llvm::StructType* range_ = nullptr;
    llvm::StructType* arraySpan_ = nullptr;
    llvm::StructType* jsonOptions_ = nullptr;
    llvm::StructType* closureCell_ = nullptr;
};

}  // namespace bezel::codegen
