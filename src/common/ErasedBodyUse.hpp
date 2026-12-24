#pragma once

// §2.8.3 rule 4 / §14.1 (v0.366): the defining module compiles one body for each
// member of a generic class, with every type parameter of the class
// represented as an `int`. An importer that cannot rebuild a member's body
// from the metadata calls that compiled body, which is right for another
// instantiation only when nothing the body does depends on the type arguments.
//
// `ErasedBodyUse` is what the defining module's code generator established
// about that one compiled body, and about the bodies that it runs. It crosses
// the module boundary in the member's metadata, so the importer reads a fact
// about the code it is going to call instead of guessing one from the body's
// text.
//
// The record is closed: it says nothing until the recorder has seen the whole
// body and had a case of its own for every construct in it (`gap`). What the
// recorder does not know how to read is never taken for "does not depend".

#include <cstdint>
#include <string>
#include <vector>

namespace bezel::common {

struct ErasedBodyUse {
    // A member of the object that the body addresses: its index in the object's
    // layout, and the byte offset the compiled body uses for it.
    struct Slot {
        std::uint32_t index = 0;
        std::uint64_t offset = 0;
        bool operator==(const Slot&) const = default;
    };

    // The first construct for which the recorder has no case, in the body or in
    // a body that it runs. Only `None` makes the record a proof; with any other
    // value the body is never called from another module. A record starts as
    // `NotScanned`, and a value this compiler does not know reads as that.
    enum class Gap : std::uint8_t {
        NotScanned = 0,
        None,
        LocalType,        // a type declared in the body
        Event,            // an event of the class
        ExtensionMember,  // an extension member used on the object
        ObjectMember,     // a member of the object that has no symbol
        Synthesized,      // a member that has no declaration in the module
        ImportedBase,     // a member, or a contract, of a class of another
                          // module that carries no record
        Expression,       // an expression of a kind that has no case
        Statement,        // a statement of a kind that has no case
        Pattern,          // a pattern of a kind that has no case
        Name,             // a name that stands for a symbol of a kind that has
                          // no case
        Last = Name,
    };
    Gap gap = Gap::NotScanned;

    // The body computes with a value, or names a type, whose representation
    // follows a type parameter of the class. Such a body is right where every
    // type argument is `int`.
    bool usesTypeParameter = false;
    // The body asks what a type parameter IS: a type test, a cast, a type
    // pattern, a `catch` type, `typeof`, a static member that the argument
    // supplies; or it uses the static state of the class, of which every
    // instantiation has its own. The placeholder is laid out like `int` but is
    // not the type `int`, so such a body is right at no argument.
    bool dependsOnTypeIdentity = false;
    // The body tests a field of the type `T?` for `null`, and uses `T` in no
    // other way through it. A nullable value has its tag in the same place
    // whatever the value is; a nullable reference has no tag.
    bool testsNullOfTypeParameter = false;
    // The member does nothing with a value of the type parameter but move it:
    // it reads and writes places of the parameter's own type and answers with
    // one, and neither computes with such a value, compares it, converts it
    // nor hands it to a call. Other things the body may do. Such a body is the
    // same for every argument that is stored as an `int` is (`uint`, `char`,
    // an enum), whatever the argument means. Proven from the member's text or
    // from its code, so it starts as false.
    bool onlyMovesValues = false;
    // In index order, each index once.
    std::vector<Slot> storage;

    // A member of the object that the body reaches through a slot of the
    // object (§12.1) and not by name: a virtual member that it calls on the
    // object, and every member that a slot holds once the body hands the
    // object to code outside its class. The record says nothing about the body
    // of such a member: what the slot holds is decided for each instantiation,
    // so the importer asks about that body in its turn. Sorted, each once.
    struct Slotted {
        std::string name;             // empty for an indexer
        bool method = false;          // else a property or an indexer
        std::uint32_t parameters = 0; // of a method
        auto operator<=>(const Slotted&) const = default;
    };
    std::vector<Slotted> slotted;

    bool complete() const { return gap == Gap::None; }
    bool operator==(const ErasedBodyUse&) const = default;
};

}  // namespace bezel::common
