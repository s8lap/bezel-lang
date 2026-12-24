#include "codegen/RuntimeTypes.hpp"

#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"

namespace bezel::codegen {

namespace {

llvm::Type* i1(llvm::LLVMContext& c) { return llvm::Type::getInt1Ty(c); }
llvm::Type* i8(llvm::LLVMContext& c) { return llvm::Type::getInt8Ty(c); }
llvm::Type* i32(llvm::LLVMContext& c) { return llvm::Type::getInt32Ty(c); }
llvm::Type* i64(llvm::LLVMContext& c) { return llvm::Type::getInt64Ty(c); }
llvm::Type* ptr(llvm::LLVMContext& c) { return llvm::PointerType::get(c, 0); }

}  // namespace

llvm::StructType* RuntimeTypes::stringType() {
    auto& c = context_;
    if (!string_)
        string_ = llvm::StructType::create(
            c, {ptr(c), i64(c), i8(c), i64(c)}, "bz.string");
    return string_;
}

llvm::StructType* RuntimeTypes::decimalStructType() {
    auto& c = context_;
    if (!decimal_)
        decimal_ = llvm::StructType::create(
            c, {i32(c), i32(c), i32(c), i32(c)}, "bz.decimal");
    return decimal_;
}

llvm::Constant* RuntimeTypes::decimalConstant(
    const std::array<std::uint32_t, 4>& words) {
    std::array<llvm::Constant*, 4> fields{};
    for (std::size_t i = 0; i < words.size(); ++i)
        fields[i] = llvm::ConstantInt::get(i32(context_), words[i]);
    return llvm::ConstantStruct::get(decimalStructType(), fields);
}

llvm::StructType* RuntimeTypes::guidStructType() {
    auto& c = context_;
    if (!guid_)
        guid_ = llvm::StructType::create(c, {i64(c), i64(c)}, "bz.guid");
    return guid_;
}

llvm::StructType* RuntimeTypes::rangeStructType() {
    auto& c = context_;
    if (!range_)
        range_ = llvm::StructType::create(
            c, {i64(c), i64(c), i64(c), i8(c)}, "bz.range");
    return range_;
}

llvm::StructType* RuntimeTypes::arraySpanStructType() {
    auto& c = context_;
    if (!arraySpan_)
        arraySpan_ = llvm::StructType::create(
            c, {ptr(c), i32(c), i32(c)}, "bz.arrayspan");
    return arraySpan_;
}

llvm::StructType* RuntimeTypes::jsonOptionsStructType() {
    auto& c = context_;
    if (!jsonOptions_)
        jsonOptions_ = llvm::StructType::create(
            c, {i1(c), i32(c), i1(c), i1(c), i32(c)}, "bz.json_options");
    return jsonOptions_;
}

llvm::StructType* RuntimeTypes::closureCellType() {
    auto& c = context_;
    if (!closureCell_)
        closureCell_ = llvm::StructType::create(
            c,
            {ptr(c), ptr(c), i64(c), ptr(c), i64(c), i8(c), ptr(c), ptr(c)},
            "bz.closure");
    return closureCell_;
}

}  // namespace bezel::codegen
