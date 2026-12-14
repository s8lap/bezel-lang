#pragma once

// The stdlib §2.14 AGENT SURFACE — the member set of the built-in
// `ISerializer` write interface and of the `IDeserializer` read interface.
//
// fix #10244 (spec §11.2 / §5.1 / §14.2, stdlib §2.14, v0.361).
//
// WHY THE SURFACE IS STATED HERE.  The built-in agent interfaces carry NO
// user `TypeDecl`: sema's ordinary §14.2 walk over an interface's OWN
// members never sees them, and they carry no `TypeSymbol` at all.  So the
// surface they declare is stated ONCE, here, and read by both of the places
// that must answer a question about it:
//
//   * the BACKEND's §11.2 conformance check, which compares an implementing
//     class's member against the surface (src/codegen/
//     LlvmBackend_Serialization.cpp); and
//   * SEMA's §5.1 check at an agent-interface-typed CALL SITE, which
//     compares an argument against the surface's parameter type
//     (src/sema/ExprTypecheck_Calls.cpp).
//
// A second copy of the table would be a second answer to "what does §2.14
// declare", and the two could drift — the §11.2 check would admit a class
// the §5.1 check then judged against a different signature.
//
// THE MEMBER NAMES are the same set `ExprTypecheck_Exprs.cpp`'s
// `builtinInstanceSurfaces()` lists for `ISerializer` / `IDeserializer` (the
// closed-surface refusal of §26.5 rule 2 draws its "no member" diagnostic
// from that table); the two agree by construction because both are stated
// from stdlib §2.14's declarations.
//
// `paramName` is the parameter's NAME as §2.14 declares it.  Sema's §5.1
// diagnostic names the parameter ("the argument `value` to call to
// `WriteInt` …"), so the name must be the interface's own for the agent
// path and the ordinary-interface path to say the SAME thing about the same
// argument.

#include "sema/TypeRef.hpp"

#include <cstddef>
#include <string_view>

namespace bezel::sema {

// One member of the §2.14 agent surface.
//
// `param` is the parameter's type (`PrimitiveType::None`: the member takes no
// parameter) and `ret` the return type (`None`: unit).
struct AgentSurfaceMember {
    const char* name;
    PrimitiveType param;
    PrimitiveType ret;
    const char* paramName;
};

// stdlib §2.14 — the `ISerializer` write surface.  Every member returns unit
// and takes at most one parameter.
inline constexpr AgentSurfaceMember kAgentSerializerSurface[] = {
    {"WriteInt",       PrimitiveType::Long,    PrimitiveType::None, "value"},
    {"WriteUInt",      PrimitiveType::ULong,   PrimitiveType::None, "value"},
    {"WriteFloat",     PrimitiveType::Double,  PrimitiveType::None, "value"},
    {"WriteDecimal",   PrimitiveType::Decimal, PrimitiveType::None, "value"},
    {"WriteBool",      PrimitiveType::Bool,    PrimitiveType::None, "value"},
    {"WriteString",    PrimitiveType::String,  PrimitiveType::None, "value"},
    {"WriteChar",      PrimitiveType::Char,    PrimitiveType::None, "value"},
    {"WriteNull",      PrimitiveType::None,    PrimitiveType::None, ""},
    {"BeginObject",    PrimitiveType::Int,     PrimitiveType::None, "fieldCount"},
    {"WriteFieldName", PrimitiveType::String,  PrimitiveType::None, "name"},
    {"EndObject",      PrimitiveType::None,    PrimitiveType::None, ""},
    {"BeginArray",     PrimitiveType::Int,     PrimitiveType::None, "elementCount"},
    {"EndArray",       PrimitiveType::None,    PrimitiveType::None, ""},
};

// stdlib §2.14 — the `IDeserializer` read surface, the mirror of the write
// surface: every member takes NO parameter and returns a value.
inline constexpr AgentSurfaceMember kAgentDeserializerSurface[] = {
    {"ReadInt",         PrimitiveType::None, PrimitiveType::Long,    ""},
    {"ReadUInt",        PrimitiveType::None, PrimitiveType::ULong,   ""},
    {"ReadFloat",       PrimitiveType::None, PrimitiveType::Double,  ""},
    {"ReadDecimal",     PrimitiveType::None, PrimitiveType::Decimal, ""},
    {"ReadBool",        PrimitiveType::None, PrimitiveType::Bool,    ""},
    {"ReadString",      PrimitiveType::None, PrimitiveType::String,  ""},
    {"ReadChar",        PrimitiveType::None, PrimitiveType::Char,    ""},
    {"TryReadNull",     PrimitiveType::None, PrimitiveType::Bool,    ""},
    {"BeginObject",     PrimitiveType::None, PrimitiveType::Int,     ""},
    {"ReadFieldName",   PrimitiveType::None, PrimitiveType::String,  ""},
    {"SkipValue",       PrimitiveType::None, PrimitiveType::None,    ""},
    {"EndObject",       PrimitiveType::None, PrimitiveType::None,    ""},
    {"BeginArray",      PrimitiveType::None, PrimitiveType::Int,     ""},
    {"HasMoreElements", PrimitiveType::None, PrimitiveType::Bool,    ""},
    {"EndArray",        PrimitiveType::None, PrimitiveType::None,    ""},
};

// The §2.14 surface of one agent, and its size.
inline const AgentSurfaceMember* agentSurfaceOf(bool serializer,
                                                std::size_t& count) {
    if (serializer) {
        count = sizeof(kAgentSerializerSurface) /
                sizeof(kAgentSerializerSurface[0]);
        return kAgentSerializerSurface;
    }
    count = sizeof(kAgentDeserializerSurface) /
            sizeof(kAgentDeserializerSurface[0]);
    return kAgentDeserializerSurface;
}

// The §2.14 surface member named `name`, or null when the surface declares
// no such member.
inline const AgentSurfaceMember* agentSurfaceMemberNamed(bool serializer,
                                                         std::string_view name) {
    std::size_t count = 0;
    const AgentSurfaceMember* surface = agentSurfaceOf(serializer, count);
    for (std::size_t i = 0; i < count; ++i)
        if (name == surface[i].name) return &surface[i];
    return nullptr;
}

}  // namespace bezel::sema
