#pragma once

// stdlib §2.14 / §2.15 (v0.360, #2349): the recognized deserialization
// factory, matched by its exact shape. Kept out of Symbol.hpp (which nearly
// every translation unit includes) because only the facade's readers need it.

namespace bezel::sema {

class SemaContext;
struct MethodSymbol;
struct TypeSymbol;

// The RECOGNIZED deserialization factory of `t` — the one member of the exact
// §2.14 shape `static method Deserialize(d: IDeserializer)` (whose return is
// `T`, `owned T` or `owned Shared<C>`) — or null when `t` declares none. The
// protocol recognizes the entry by name AND shape, so another `Deserialize`
// overload (`Deserialize(s: string)`) is an ordinary method, never the
// factory. The ONE matcher behind every reader that must agree on the
// factory: sema's facade checks (checkMethodGenericConstraints), codegen's
// `T.Deserialize(d)` binder in the facade bodies (lowerCallDispatch) and the
// facade freshness arm (isProvablyFreshRecordFactoryMethod).
const MethodSymbol* recognizedDeserializeFactory(const TypeSymbol* t,
                                                 const SemaContext& ctx);

// Does `t` declare ANY method named `Deserialize`? The implementation's §9.8
// synthesis-suppression test (LlvmBackend_Serialization.cpp
// hasHandWrittenMethod): such a type has no synthesized factory, so it reads
// through `recognizedDeserializeFactory` or not at all.
bool declaresDeserializeMethod(const TypeSymbol* t);

}  // namespace bezel::sema
