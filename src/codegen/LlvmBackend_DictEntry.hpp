#pragma once

// fix #10023 (spec §17.5, stdlib §4.8, v0.361): the ONE entry-shaped
// `Dictionary<K, V>` probe — the `ICollection<DictionaryEntry<K, V>>` forms of
// stdlib §4.8, reached from BOTH the CALL path and the OPERATOR path.
//
// WHAT §4.8 DECLARES. stdlib §4.8 (v0.355, verbatim):
//
//   "The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms (reachable
//    per §1's elision rule) behave as follows: `Add(entry)` is
//    `Add(entry.Key, entry.Value)` — `ArgumentException` on a present key;
//    `Contains(entry)` is `true` iff the key is present **and** the stored
//    value equals `entry.Value` under the type's standard equality;
//    `Remove(entry)` removes only when both match, else returns `false` with
//    no change."
//
// `Dictionary<K, V>` declares that conformance (docs/Bezel_For_Code_Generation.md
// §5: `public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`), so
// `Contains(entry)` is a public member of the class BESIDE its own keyed
// `Contains(key: K)` (stdlib §1's elision rule). `OwningDictionary<K, V>` (§4.9)
// (stdlib §4.9) conforms to `IDisposable` ONLY and `SortedDictionary<K, V>`
// (stdlib §4.17) conforms to the READ-ONLY `IReadOnlyCollection<T>` (§4.1) — and
// `IReadOnlyCollection<T>` declares NO `Contains` (stdlib §4.1) — so NEITHER
// declares an entry form.
//
// WHY THIS HEADER EXISTS. Two paths ask the SAME question — "does this
// dictionary hold this ENTRY?" — and §17.5 makes them ONE question:
//
//   1. the CALL path: `d.Contains(e)` (LlvmBackend_Calls.cpp's `dictEntryForm`
//      block, fix #8169);
//   2. the OPERATOR path: `e in d` — spec §17.5: "`x in collection` evaluates
//      to `true` if `collection.Contains(x)` is true", and "the left operand
//      is admitted exactly when it is admissible as that call's argument".
//
// So `e in d` IS `d.Contains(e)` — not "behaves like it". One implementation,
// not two, is what keeps them from drifting; a second copy of the probe is
// exactly how the operator path came to disagree with the call path in the
// first place (fix #10023: the operator path lowered the entry as a KEY and
// emitted malformed IR — "Invalid operand types for ICmp instruction" — while
// the call path had an entry arm all along).
//
// `LlvmBackend_impl.hpp` is included by EVERY `LlvmBackend_*` translation
// unit (CLAUDE.md, *Style and conventions*: "Avoid gratuitous edits to
// widely-included headers"), so the implementation lives here and is included
// by exactly the two units that read it.
//
// THE TWO MEMBERS.
//
//   `emitDictEntryFields` — reads the entry's own `Key` and `Value` out of the
//   `{K, V}` struct the entry is stored in: the SAME read the §4.8 field-read
//   arm (`entry.Key` / `entry.Value`; #548 / #2471 / #3876) performs, with the
//   same capture-cell handling (a CAPTURED entry local's `locals_` entry is
//   REBOUND to the ptr-sized cell-HOLDER alloca and the real `{K, V}` struct
//   lives in the heap cell the holder points AT — `boxedStorage` is the
//   funnel every other boxed read/write already goes through).
//
//   `emitDictEntryMatch` — §4.8's probe: ONE `bz_dict_try_get_*` (which
//   answers "present" AND yields the stored value) followed by the type's
//   standard equality — the authority the collection equality search uses
//   (`emitRemoveElementEquality`: §8.3 record structural equality, §8.4 class
//   `Equals`/reference identity, §4.6 string content, §9.2 value equality).
//   The value comparison runs ONLY on the present path: an aggregate V is
//   heap-boxed, and the miss path's slot holds null — loading the box there
//   would be a null dereference.

#include "common/BuiltinRegistry.hpp"  // common::isOwningPrefixedName — §4.9's
                                       // owning-family head test
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

// The entry's own Key and Value. `entryTy` is the entry's `DictionaryEntry<K,
// V>` TypeRef (the receiver's element type); `entryExpr` is the SOURCE
// expression the entry was read from. False when the entry cannot be read
// (no type, no lowered component type, or a source that is not a struct).
inline bool Emitter::emitDictEntryFields(const ast::Expr* entryExpr,
                                          const sema::TypeRef* entryTy,
                                          llvm::Value*& keyOut,
                                          llvm::Value*& valOut) {
    if (!entryExpr || !entryTy) return false;
    if (entryTy->genericArgs.size() < 2) return false;
    llvm::Type* kTy = lowerTypeRef(entryTy->genericArgs[0]);
    llvm::Type* vTy = lowerTypeRef(entryTy->genericArgs[1]);
    if (!kTy || !vTy) return false;
    llvm::StructType* entryStTy = llvm::StructType::get(llvm_, {kTy, vTy});
    llvm::Value* base = nullptr;
    if (llvm::AllocaInst* slot = localSlot(*entryExpr)) {
        llvm::Type* baseElemTy = nullptr;
        base = boxedStorage(slot, baseElemTy);
        // fix #10082 (stdlib §4.8, §7.2, v0.361): a NARROWED
        // `DictionaryEntry<K, V>?` local (`if e <> null then d.Contains(e)`)
        // keeps its NULLABLE slot -- the tagged `{i8 hasValue; {K, V}}`
        // struct -- though its use-site type is the bare entry. Read the
        // payload (field 1), not the slot as `{K, V}`. The test is on the
        // slot's LLVM storage type (uniqued literal structs), the one thing
        // that cannot be narrowed away.
        if (base && baseElemTy && baseElemTy != entryStTy) {
            sema::TypeRef nullEntry = *entryTy;
            nullEntry.nullable = true;
            if (baseElemTy == nullableValueStructTy(&nullEntry))
                base = builder_.CreateStructGEP(
                    llvm::cast<llvm::StructType>(baseElemTy), base, 1,
                    "de.payload");
        }
    } else if (llvm::Value* v = lowerExpr(*entryExpr)) {
        if (!v->getType()->isStructTy()) return false;
        llvm::AllocaInst* tmp = entryAlloca(entryStTy);
        builder_.CreateStore(v, tmp);
        base = tmp;
    } else {
        return false;
    }
    keyOut = builder_.CreateLoad(
        kTy, builder_.CreateStructGEP(entryStTy, base, 0, "de.key"), "de.key");
    valOut = builder_.CreateLoad(
        vTy, builder_.CreateStructGEP(entryStTy, base, 1, "de.val"), "de.val");
    return true;
}

// §4.8's entry-form probe: `true` iff `recv` holds the key `ek` AND the
// stored value equals `ev` (the entry's own Value) under the type's standard
// equality. `recvTy` is the RECEIVER's `Dictionary<K, V>` TypeRef — it
// supplies the key kind (generic vs the string fast path) and the value kind.
//
// Null on an internal failure (the caller treats that as "this expression
// does not lower", exactly as every other emitter arm does).
inline llvm::Value* Emitter::emitDictEntryMatch(llvm::Value* recv,
                                                 llvm::Value* ek,
                                                 llvm::Value* ev,
                                                 const sema::TypeRef* recvTy) {
    if (!recv || !ek || !ev || !recvTy) return nullptr;
    // `keyTy` is non-null for every generic-backed key and null ONLY for the
    // string key (the same discriminator every named dictionary member uses).
    const sema::TypeRef* keyTy =
        genericBackingType(recvTy, 0, /*isSet=*/false, nullptr);
    const sema::TypeRef* valTy =
        (recvTy->genericArgs.size() > 1) ? recvTy->genericArgs[1] : nullptr;
    // §28.11: the VALUE slot's policy — the same lookup the call path's
    // `dictValPol` hoist performs (OwningDictionary owns its values; the
    // borrowing Dictionary borrows / runtime-manages them).
    bool dictValIsOwning =
        common::isOwningPrefixedName(recvTy->headName());
    const ElementPolicy dictValPol = elementPolicyFor(valTy, dictValIsOwning);
    llvm::Type* valLlvm = valTy ? lowerTypeRef(valTy) : ptrTy();
    if (!valLlvm) valLlvm = ptrTy();
    auto* tmpSlot = entryAlloca(ptrTy());
    // §28.11, #891: pre-null the slot so the miss path — where
    // `bz_dict_try_get_*` does NOT write — reads null, not stack garbage
    // (the same pre-null TryGetValue does).
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), tmpSlot);
    llvm::Value* found;
    if (keyTy) {
        // The generic-key path: spill the key to a slot the runtime hashes by
        // `key_size` bytes. A record key reaching us as a pointer is already
        // an address; any other value (scalar/enum) is stored into a slot of
        // its natural LLVM type.
        llvm::Value* kp;
        if (hashKeyRecordOfRef(keyTy) && ek->getType()->isPointerTy()) {
            kp = ek;
        } else {
            llvm::AllocaInst* slot = entryAlloca(ek->getType());
            builder_.CreateStore(ek, slot);
            kp = slot;
        }
        auto* fn = runtime_.declare("bz_dict_try_get_gen", i1(),
                                    {ptrTy(), ptrTy(), ptrTy()});
        found = builder_.CreateCall(fn, {recv, kp, tmpSlot}, "de.found");
    } else {
        // The string-key fast path: the (data, code-point length, storage
        // width) TRIPLE every string-key runtime entry point takes (§4.6 —
        // the width is not optional, the table treats a code-point count as a
        // byte count without it). `dictStringKeyOperand` is the ONE encoder
        // every named string-key member shares, so an ABSENT key (`null` at a
        // `Dictionary<string?, V>`) encodes like every other string key
        // instead of reading through the null pointer (#6540).
        llvm::Value* k = dictStringKeyOperand(ek);
        llvm::Value* kd = loadStringData(k);
        llvm::Value* kl = loadStringLen(k);
        llvm::Value* kw = loadStringWidth(k);
        auto* fn = runtime_.declare("bz_dict_try_get_str", i1(),
                                    {ptrTy(), ptrTy(), i64(), i8(), ptrTy()});
        found = builder_.CreateCall(fn, {recv, kd, kl, kw, tmpSlot}, "de.found");
    }
    // The value comparison runs ONLY on the present path: an aggregate V is
    // heap-boxed, and the miss path's slot holds null — loading the box there
    // would be a null dereference.
    auto* missBB = llvm::BasicBlock::Create(llvm_, "de.miss", currentFn_);
    auto* hitBB  = llvm::BasicBlock::Create(llvm_, "de.hit", currentFn_);
    auto* eqBB   = llvm::BasicBlock::Create(llvm_, "de.eq", currentFn_);
    auto* neqBB  = llvm::BasicBlock::Create(llvm_, "de.neq", currentFn_);
    auto* endBB  = llvm::BasicBlock::Create(llvm_, "de.end", currentFn_);
    builder_.CreateCondBr(found, hitBB, missBB);
    // missBB: the key is absent — §4.8's answer is `false`, and nothing
    // changes.
    builder_.SetInsertPoint(missBB);
    llvm::Value* missVal = builder_.getFalse();
    builder_.CreateBr(endBB);
    llvm::BasicBlock* missEnd = builder_.GetInsertBlock();
    // hitBB: the key is present — compare the stored value with the entry's
    // Value.
    builder_.SetInsertPoint(hitBB);
    llvm::Value* valPtr = builder_.CreateLoad(ptrTy(), tmpSlot, "de.vptr");
    // Decode the stored void* into the value's own representation — the same
    // decode TryGetValue/GetOrNull perform (issue D4 / #685: an aggregate V is
    // heap-boxed and the bytes are loaded back).
    // fix #10092 (spec §15.1 / §3.2, stdlib §4.8, v0.361): the "is this V a
    // boxed aggregate" test is the SHARED predicate `dictValueIsBoxedStruct`
    // (LlvmBackend_impl.hpp), not this arm's own `isStructTy()` copy — an
    // INLINE ARRAY V lowers to the LLVM ARRAY type `[2 x ptr]`, so the
    // struct-only test sent it down the scalar arm and this decode tried to
    // `trunc` an i64 into an array type ("Trunc only produces integer").
    llvm::Value* dv;
    if (dictValueIsBoxedStruct(valLlvm)) {
        dv = builder_.CreateLoad(valLlvm, valPtr, "de.rec");
    } else if (!valLlvm->isPointerTy()) {
        llvm::Value* asI64 = builder_.CreatePtrToInt(valPtr, i64());
        dv = asI64;
        if (valLlvm->isFloatingPointTy()) {
            if (valLlvm->isDoubleTy())
                dv = builder_.CreateBitCast(asI64, valLlvm);
            else
                dv = builder_.CreateBitCast(
                    builder_.CreateTrunc(asI64, i32()), valLlvm);
        } else if (!valLlvm->isIntegerTy(64)) {
            dv = builder_.CreateTrunc(asI64, valLlvm);
        }
    } else {
        dv = valPtr;  // pointer value (string / class)
    }
    // The value slot's class-ness, read off the §28.11 element policy exactly
    // as the array family reads its element: a class/interface value compares
    // by `Equals`/identity, a string by CONTENT (§4.6) — so the string row
    // must NOT widen into the class row.
    bool dictEntryValIsClass =
        dictValPol.cat == ElementPolicy::Category::ClassOwned ||
        dictValPol.cat == ElementPolicy::Category::ClassBorrow ||
        hasObjectHeaderEquality(valTy);
    llvm::Value* eq =
        emitRemoveElementEquality(dv, ev, valTy, dictEntryValIsClass);
    if (!eq) return nullptr;
    builder_.CreateCondBr(eq, eqBB, neqBB);
    // eqBB: both the key and the value match.
    builder_.SetInsertPoint(eqBB);
    llvm::Value* eqVal = builder_.getTrue();
    builder_.CreateBr(endBB);
    llvm::BasicBlock* eqEnd = builder_.GetInsertBlock();
    // neqBB: the key is present but the value differs → `false`.
    builder_.SetInsertPoint(neqBB);
    llvm::Value* neqVal = builder_.getFalse();
    builder_.CreateBr(endBB);
    llvm::BasicBlock* neqEnd = builder_.GetInsertBlock();
    builder_.SetInsertPoint(endBB);
    auto* phi = builder_.CreatePHI(i1(), 3, "de.res");
    phi->addIncoming(missVal, missEnd);
    phi->addIncoming(eqVal, eqEnd);
    phi->addIncoming(neqVal, neqEnd);
    return phi;
}

}  // namespace bezel::codegen
