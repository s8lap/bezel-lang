// Direct unit tests for the Object-slot function-value retain / release
// entries in src/runtime/bezel_runtime_refcounting.cpp (bz_obj_fnval_retain /
// bz_obj_fnval_release), spec §28.9 and §3.1 (v0.361), issue #9543.
//
// WHAT THE ENTRIES ARE FOR. §3.1 (v0.361): "classes, interfaces, `string`,
// heap arrays (`Array<T>`, `OwningArray<T>`), and function types are reference
// types whose values are already heap-allocated and reach `Object` directly
// through the inheritance chain." So an `Object`-typed slot that holds a
// function value holds the closure cell's OBJECT VIEW (cell base + 48, whose
// word 0 is `bz_fnval_vtable`; fix #5978), and §28.9's "Runtime management
// governs the *function value itself*" means that slot must hold a reference of
// its own to keep the cell alive. The slot's occupant is known only at run
// time, so the entries act on a function-value occupant and leave every other
// occupant alone. #9543's anchor adds them as the give-back (and take) of the
// `FnSlotSink::ObjectSlot` sink kind; no sink installs them yet, so these
// direct tests are their only reader.
//
// FAIL-WITHOUT. Before #9543 neither entry exists: this file does not compile
// (`bz_obj_fnval_retain` / `bz_obj_fnval_release` are undeclared), so the
// support binary fails to build and both rows are red.
//
// The cells are built by hand, like refcount_overrelease_4547_test.cpp's: a
// zeroed block with the rc and the object-view header set. fn / env / envdtor
// are null and the hashed / disposed bytes are 0, so the last release frees
// only the block itself.

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "runtime/bezel_runtime.h"
#include "test_harness.hpp"

extern "C" void* bz_fnval_vtable[6];

namespace {

// Mirrored from src/runtime/bezel_runtime_internal.hpp / the closure layout
// comment in bezel_runtime_refcounting.cpp (file-local constants there).
constexpr std::size_t kCellSize = 64;          // fn,env,rc,envdtor,kind,flags,{vtable,sig}
constexpr std::size_t kRcOffset = 16;
constexpr std::size_t kObjViewOffset = 48;     // BZ_CLOSURE_OBJVIEW_OFFSET

int64_t rcOf(void* cell) {
    int64_t v;
    std::memcpy(&v, (uint8_t*)cell + kRcOffset, sizeof v);
    return v;
}

void setRc(void* cell, int64_t v) {
    std::memcpy((uint8_t*)cell + kRcOffset, &v, sizeof v);
}

// A cell with one reference whose object-view header names bz_fnval_vtable.
void* makeCell() {
    void* cell = std::calloc(1, kCellSize);
    setRc(cell, 1);
    void* vt = (void*)bz_fnval_vtable;
    std::memcpy((uint8_t*)cell + kObjViewOffset, &vt, sizeof vt);
    return cell;
}

}  // namespace

// A function-value occupant (the object view) is retained and released on the
// cell it views, and the last release frees the cell.
BEZEL_TEST(runtime_fnval_object_slot_spec_28_9_9543,
           function_value_occupant_is_retained_and_released) {
    void* cell = makeCell();
    void* view = (uint8_t*)cell + kObjViewOffset;
    BEZEL_EXPECT_TRUE(bz_obj_is_fnval(view) == 1);
    bz_obj_fnval_retain(view);
    BEZEL_EXPECT_TRUE(rcOf(cell) == 2);
    bz_obj_fnval_release(view);
    BEZEL_EXPECT_TRUE(rcOf(cell) == 1);
    bz_obj_fnval_release(view);  // the last reference: frees the cell
}

// Every other occupant is left alone: null, a non-function object (its word 0
// is not bz_fnval_vtable), and a function value at its FUNCTION type (the cell
// base, whose word 0 is the code pointer), which is never an `Object` slot's
// occupant.
BEZEL_TEST(runtime_fnval_object_slot_spec_28_9_9543,
           non_function_occupants_are_left_alone) {
    bz_obj_fnval_retain(nullptr);
    bz_obj_fnval_release(nullptr);

    static void* otherVtable[6] = {};
    void* obj = std::calloc(1, kCellSize);
    void* vt = (void*)otherVtable;
    std::memcpy(obj, &vt, sizeof vt);
    setRc(obj, 1);
    bz_obj_fnval_retain(obj);
    bz_obj_fnval_release(obj);
    bz_obj_fnval_release(obj);
    BEZEL_EXPECT_TRUE(rcOf(obj) == 1);
    std::free(obj);

    void* cell = makeCell();
    void* code = (void*)&otherVtable;  // any non-vtable word 0
    std::memcpy(cell, &code, sizeof code);
    bz_obj_fnval_retain(cell);
    bz_obj_fnval_release(cell);
    bz_obj_fnval_release(cell);
    BEZEL_EXPECT_TRUE(rcOf(cell) == 1);
    std::free(cell);
}
