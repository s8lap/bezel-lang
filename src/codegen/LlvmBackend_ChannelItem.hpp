#pragma once

// §30.14 / §30.15: the heap cell an aggregate `Channel<T>` item crosses in.
// A channel queue holds one pointer-sized word per item. An item type with no
// 64-bit encoding (`sema::isAggregateChannelElement`) is copied into a cell,
// and the word is the cell's address.

#include <algorithm>
#include <cstdint>

#include "llvm/IR/DataLayout.h"

namespace bezel::codegen {

// The size of that cell. The encoder allocates it and `new Channel<T>()` tells
// the runtime about it (`bz_channel_new`), so both must read it here. An empty
// record still gets one byte: 0 tells the runtime that there is no cell.
inline std::int64_t channelCellBytes(const llvm::DataLayout& layout,
                                     llvm::Type* itemTy) {
    const std::uint64_t bytes = layout.getTypeAllocSize(itemTy);
    return static_cast<std::int64_t>(std::max<std::uint64_t>(bytes, 1));
}

}  // namespace bezel::codegen
