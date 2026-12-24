#include "sema/BuiltinMethodSymbols.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"
#include "lexer/Lexer.hpp"
#include "parser/Parser.hpp"
#include "sema/TypeResolution.hpp"
#include "support/Diagnostic.hpp"

namespace bezel::sema {
namespace {

// The stdlib's declaration blocks (section in the comment), instance methods
// only. `record` is written `interface` with a `Value` base, because only the
// signatures are read. `Dispose` is left out and `DisposeAsync` only marks the
// types that have it: §27.6 refuses a reference to them. A collection is not
// here: its references have their own refusal.
constexpr std::string_view kDeclarations = R"bezel(
module Stdlib;

interface Object                                                    // spec 8.1
    method GetType(): Type;
    method Equals(other: Object?): bool;
    method GetHashCode(): int;
    method ToString(): string;
end

interface DateTime: Value                                                // 2.5
    method CompareTo(other: DateTime): int;
    method Equals(other: DateTime): bool;
    method ToUnixTimeSeconds(): long;
    method AddYears(years: int): DateTime;
    method AddMonths(months: int): DateTime;
    method AddDays(days: double): DateTime;
    method AddHours(hours: double): DateTime;
    method AddMinutes(minutes: double): DateTime;
    method AddSeconds(seconds: double): DateTime;
    method AddMilliseconds(ms: double): DateTime;
    method Add(span: TimeSpan): DateTime;
    method Subtract(other: DateTime): TimeSpan;
    method Subtract(span: TimeSpan): DateTime;
    method ToUtc(): DateTime;
    method ToLocal(): DateTime;
    method ToString(format: string): string;
end

interface TimeSpan: Value                                                // 2.5
    method CompareTo(other: TimeSpan): int;
    method Equals(other: TimeSpan): bool;
    method ToString(format: string): string;
end

interface DateOnly: Value                                                // 2.5
    method CompareTo(other: DateOnly): int;
    method Equals(other: DateOnly): bool;
    method ToDateTime(time: TimeOnly): DateTime;
    method ToString(format: string): string;
end

interface TimeOnly: Value                                                // 2.5
    method CompareTo(other: TimeOnly): int;
    method Equals(other: TimeOnly): bool;
    method ToString(format: string): string;
end

interface Guid: Value                                                    // 2.6
    method CompareTo(other: Guid): int;
    method Equals(other: Guid): bool;
    method ToString(format: string): string;
    method ToByteArray(): owned Array<byte>;
end

interface Random                                                         // 2.7
    method Next(): int;
    method Next(maxValue: int): int;
    method Next(minValue: int, maxValue: int): int;
    method NextInt64(): long;
    method NextDouble(): double;
    method NextBytes(buffer: Array<byte>);
    method NextBoolean(): bool;
end

interface IDisposable end                                                // 2.10

interface IAsyncDisposable                                               // 2.10
    method DisposeAsync(): Task;
end

interface Subscription end                                              // 2.11

interface Type                                                          // 2.13
    method IsAssignableFrom(other: Type): bool;
end

interface ISerializer                                                   // 2.14
    method WriteInt(value: long);
    method WriteUInt(value: ulong);
    method WriteFloat(value: double);
    method WriteDecimal(value: decimal);
    method WriteBool(value: bool);
    method WriteString(value: string);
    method WriteChar(value: char);
    method WriteNull();
    method BeginObject(fieldCount: int);
    method WriteFieldName(name: string);
    method EndObject();
    method BeginArray(elementCount: int);
    method EndArray();
end

interface IDeserializer                                                 // 2.14
    method ReadInt(): long;
    method ReadUInt(): ulong;
    method ReadFloat(): double;
    method ReadDecimal(): decimal;
    method ReadBool(): bool;
    method ReadString(): string;
    method ReadChar(): char;
    method TryReadNull(): bool;
    method BeginObject(): int;
    method ReadFieldName(): string;
    method SkipValue();
    method EndObject();
    method BeginArray(): int;
    method HasMoreElements(): bool;
    method EndArray();
end

interface JsonSerializer: ISerializer                                   // 2.15
    method ToBytes(): owned OwningBuffer<byte>;
end

interface JsonDeserializer: IDeserializer end

interface BinarySerializer: ISerializer
    method ToBytes(): owned OwningBuffer<byte>;
end

interface BinaryDeserializer: IDeserializer end

interface Integer<T>: Value                                              // 9.1
    method CompareTo(other: T): int;
    method Equals(other: T): bool;
    method ToString(format: string): string;
    method ToString(radix: int): string;
end

interface Floating<T>: Value                                             // 9.2
    method CompareTo(other: T): int;
    method Equals(other: T): bool;
    method ToString(format: string): string;
end

interface Char<T>: Value                                                 // 9.5
    method CompareTo(other: T): int;
    method Equals(other: T): bool;
end

interface Boolean<T>: Value                                              // 9.4
    method Equals(other: T): bool;
end

interface String                                                         // 9.6
    method Contains(value: string): bool;
    method Contains(value: char): bool;
    method StartsWith(value: string): bool;
    method EndsWith(value: string): bool;
    method IndexOf(value: char, startIndex: int): int;
    method IndexOf(value: string, startIndex: int): int;
    method LastIndexOf(value: char): int;
    method LastIndexOf(value: string): int;
    method Substring(startIndex: int): string;
    method Substring(startIndex: int, length: int): string;
    method AsSpan(): ReadOnlyStringSpan;
    method AsSpan(start: int): ReadOnlyStringSpan;
    method AsSpan(start: int, length: int): ReadOnlyStringSpan;
    method AsSpan(r: Range<int>): ReadOnlyStringSpan;
    method Trim(): string;
    method Trim(chars: IEnumerable<char>): string;
    method TrimStart(): string;
    method TrimEnd(): string;
    method ToUpper(): string;
    method ToLower(): string;
    method Replace(oldChar: char, newChar: char): string;
    method Replace(oldValue: string, newValue: string): string;
    method PadLeft(totalWidth: int, paddingChar: char): string;
    method PadRight(totalWidth: int, paddingChar: char): string;
    method PadCenter(totalWidth: int, paddingChar: char): string;
    method Insert(startIndex: int, value: string): string;
    method Remove(startIndex: int): string;
    method Remove(startIndex: int, length: int): string;
    method Split(separator: char): owned Array<string>;
    method Split(separator: string): owned Array<string>;
    method Split(separators: Array<char>): owned Array<string>;
    method CompareTo(other: string): int;
    method CompareTo(other: string, ignoreCase: bool): int;
    method Equals(other: string): bool;
    method Equals(other: string?, ignoreCase: bool): bool;
    method ToCharArray(): owned Array<char>;
end

interface Shared<T>                                                     // 2.16
    method Clone(): owned Shared<T>;
    method Get(): T;
    method Downgrade(): owned Weak<T>;
end

interface Weak<T>                                                       // 2.16
    method TryUpgrade(): owned Shared<T>?;
end

interface ScopeGuard                                                     // 2.21
    method Dismiss();
end

interface StringBuilder                                                  // 3.1
    method Append(value: string): StringBuilder;
    method Append(value: char): StringBuilder;
    method Append(value: Object): StringBuilder;
    method Append(value: bool): StringBuilder;
    method Append(value: int): StringBuilder;
    method Append(value: byte): StringBuilder;
    method Append(value: sbyte): StringBuilder;
    method Append(value: short): StringBuilder;
    method Append(value: ushort): StringBuilder;
    method Append(value: uint): StringBuilder;
    method Append(value: long): StringBuilder;
    method Append(value: ulong): StringBuilder;
    method Append(value: float): StringBuilder;
    method Append(value: double): StringBuilder;
    method Append(value: decimal): StringBuilder;
    method Append(value: ReadOnlyStringSpan): StringBuilder;
    method AppendLine(): StringBuilder;
    method AppendLine(value: string): StringBuilder;
    method AppendFormat(format: string, args: Array<Object>): StringBuilder;
    method Insert(index: int, value: string): StringBuilder;
    method Remove(startIndex: int, length: int): StringBuilder;
    method Replace(oldValue: string, newValue: string): StringBuilder;
    method Clear(): StringBuilder;
end

interface Encoding                                                       // 3.2
    method GetBytes(s: string): owned Array<byte>;
    method GetBytes(s: string, destination: Span<byte>): int;
    method GetBytes(s: ReadOnlyStringSpan, destination: Span<byte>): int;
    method GetBytes(s: ReadOnlyStringSpan): owned Array<byte>;
    method GetString(bytes: Array<byte>): string;
    method GetString(bytes: ReadOnlySpan<byte>): string;
    method GetString(bytes: ReadOnlyArraySpan<byte>): string;
    method GetByteCount(s: string): int;
    method GetByteCount(s: ReadOnlyStringSpan): int;
end

interface ReadOnlyStringSpan: Value                                      // 3.3
    method Slice(start: int, length: int): ReadOnlyStringSpan;
    method Slice(start: int): ReadOnlyStringSpan;
    method Slice(r: Range<int>): ReadOnlyStringSpan;
    method IndexOf(value: char): int;
    method IndexOf(value: ReadOnlyStringSpan): int;
    method IndexOf(value: string): int;
    method Contains(value: char): bool;
    method Contains(value: ReadOnlyStringSpan): bool;
    method Contains(value: string): bool;
    method StartsWith(prefix: ReadOnlyStringSpan): bool;
    method StartsWith(prefix: string): bool;
    method EndsWith(suffix: ReadOnlyStringSpan): bool;
    method EndsWith(suffix: string): bool;
    method SequenceEqual(other: ReadOnlyStringSpan): bool;
    method SequenceEqual(other: string): bool;
    method SequenceEqual(other: ReadOnlySpan<char>): bool;
    method SequenceEqual(other: ReadOnlyArraySpan<char>): bool;
    method CopyTo(destination: Span<char>);
end

interface CancellationToken: Value                                       // 6.1
    method ThrowIfCancellationRequested();
    method Register(scoped callback: () -> ()): owned Subscription;
end

interface CancellationTokenSource                                        // 6.1
    method Cancel();
    method CancelAfter(delay: TimeSpan);
end

interface Mutex                                                          // 6.2
    method Acquire(): owned Lock;
    method TryAcquire(timeout: TimeSpan): owned Lock?;
    method AcquireAsync(token: CancellationToken): OwningTask<Lock>;
    method TryAcquireAsync(timeout: TimeSpan, token: CancellationToken): OwningTask<Lock?>;
end

interface Lock end

interface Semaphore                                                      // 6.3
    method Acquire(): owned SemaphoreToken;
    method TryAcquire(timeout: TimeSpan): owned SemaphoreToken?;
    method AcquireAsync(token: CancellationToken): OwningTask<SemaphoreToken>;
    method TryAcquireAsync(timeout: TimeSpan, token: CancellationToken): OwningTask<SemaphoreToken?>;
end

interface SemaphoreToken end

interface Atomic<T>                                                      // 6.4
    method Exchange(value: T): T;
    method CompareExchange(expected: T, replacement: T): T;
end

interface AtomicInteger<T>                                               // 6.4
    method Exchange(value: T): T;
    method CompareExchange(expected: T, replacement: T): T;
    method Increment(): T;
    method Decrement(): T;
    method Add(delta: T): T;
end

interface IEvent<T>                                                      // 6.5
    method Subscribe(scoped handler: (T) -> ()): owned Subscription;
end

interface IAsyncEvent<T>
    method Subscribe(scoped handler: (T) -> Task): owned Subscription;
end

interface ISharedEvent<T>
    method Subscribe(handler: (T) -> ()): owned Subscription;
end

interface EventSource<T>
    method Subscribe(scoped handler: (T) -> ()): owned Subscription;
    method Raise(payload: T);
    method Add(scoped handler: (T) -> ());
    method Remove(handler: (T) -> ());
end

interface AsyncEventSource<T>
    method Subscribe(scoped handler: (T) -> Task): owned Subscription;
    method RaiseAsync(payload: T): Task;
    method Add(scoped handler: (T) -> Task);
    method Remove(handler: (T) -> Task);
end

interface SharedEventSource<T>
    method Subscribe(handler: (T) -> ()): owned Subscription;
    method Raise(payload: T);
    method Add(handler: (T) -> ());
    method Remove(handler: (T) -> ());
end

interface TaskCompletionSource<T>                                        // 6.6
    method SetResult(result: T);
    method SetException(owned exception: Exception);
    method SetCancelled();
    method TrySetResult(result: T): bool;
    method TrySetException(owned exception: Exception): bool;
    method TrySetCancelled(): bool;
end

interface OwningTaskCompletionSource<T>
    method SetResult(owned result: T);
    method SetException(owned exception: Exception);
    method SetCancelled();
    method TrySetResult(owned result: T): bool;
    method TrySetException(owned exception: Exception): bool;
    method TrySetCancelled(): bool;
end

interface TaskCompletionSource
    method SetResult();
    method SetException(owned exception: Exception);
    method SetCancelled();
    method TrySetResult(): bool;
    method TrySetException(owned exception: Exception): bool;
    method TrySetCancelled(): bool;
end

interface Channel<T>                                                     // 6.9
    method NewSender(): owned ChannelSender<T>;
    method Close();
    method Receive(): OwningTask<T>;
    method TryReceive(out owned item: T?): bool;
    method ReceiveAll(): IOwningAsyncEnumerable<T>;
end

interface ChannelSender<T>
    method Send(owned item: T);
    method SendAsync(owned item: T): Task;
end

interface TaskScope                                                     // 6.10
    method CancelAfter(delay: TimeSpan);
    method Cancel();
    method Spawn(scoped body: () -> Task);
    method Join(): Task;
end

interface Stream                                                         // 7.1
    method Read(buffer: Array<byte>, offset: int, count: int): int;
    method Read(buffer: Span<byte>): int;
    method Write(buffer: Array<byte>, offset: int, count: int);
    method Write(buffer: ReadOnlySpan<byte>);
    method Flush();
    method Seek(offset: long, origin: SeekOrigin): long;
    method ReadAll(): owned Array<byte>;
    method ReadAllAsync(token: CancellationToken): OwningTask<Array<byte>>;
end

interface FileStream: Stream end                                         // 7.2

interface TextReader                                                     // 7.4
    method Read(): int;
    method ReadLine(): string?;
    method ReadToEnd(): string;
end

interface TextWriter
    method Write(value: string);
    method Write(value: char);
    method Write(value: Object);
    method WriteLine();
    method WriteLine(value: string);
    method WriteLine(value: Object);
    method Flush();
end

interface Stopwatch                                                      // 8.1
    method Start();
    method Stop();
    method Reset();
end

interface Range<T>: Value                                               // 9.8
    method Contains(value: T): bool;
end

interface IntPtr: Value                                                 // 10.0
    method Equals(other: IntPtr): bool;
end

interface UIntPtr: Value
    method Equals(other: UIntPtr): bool;
end

interface CString                                                       // 10.1
    method ToBytes(): owned Array<byte>;
end

interface RawBytes                                                       // 10.3
    method CopyTo(destination: Array<byte>, destOffset: int);
end
)bezel";

// The parsed blocks. They live for the whole process: every TypeRef made from
// them keeps its `ast::Type`.
struct Declarations {
    DiagnosticEngine diagnostics;
    Lexer lexer{kDeclarations, diagnostics};
    Parser parser{lexer, diagnostics};
    std::unique_ptr<ast::SourceFile> file = parser.parseCompilationUnit();

    const ast::TypeDecl* find(std::string_view head, std::size_t arity) const {
        if (!file) return nullptr;
        for (const auto& d : file->topDecls) {
            const auto* td = dynamic_cast<const ast::TypeDecl*>(d.get());
            if (td && td->name == head && td->genericParams.size() == arity)
                return td;
        }
        return nullptr;
    }
};

const Declarations& declarations() {
    static const Declarations d;
    return d;
}

using Args = std::unordered_map<std::string_view, TypeRef*>;

// The type `t` names, with `args` for the declaring type's parameters. A
// built-in head resolves to the ref the resolver gives a `Stopwatch` written in
// the program: Named, with its syntax and no declaration.
TypeRef* typeOf(SemaContext& ctx, const ast::Type& t, const Args& args) {
    auto* ref = ctx.makeTypeRef();
    ref->astNode = &t;
    ref->nullable = t.nullable;
    if (t.kind == ast::TypeKind::Unit) {
        ref->kind = TypeRef::Kind::Unit;
        return ref;
    }
    if (t.kind == ast::TypeKind::Function) {
        ref->kind = TypeRef::Kind::Function;
        ref->funcReturnOwned = t.funcReturnOwned;
        for (const auto& p : t.funcParams) {
            TypeRef::FuncParam fp;
            fp.modifier = p.modifier;
            fp.name = p.name;
            if (p.type) fp.type = typeOf(ctx, *p.type, args);
            ref->funcParams.push_back(std::move(fp));
        }
        if (t.funcReturn) ref->funcReturn = typeOf(ctx, *t.funcReturn, args);
        return ref;
    }
    const std::string_view name =
        t.name && !t.name->parts.empty() ? t.name->parts[0] : std::string_view();
    if (auto it = args.find(name); it != args.end()) {
        if (!t.nullable || it->second->nullable) return it->second;
        *ref = *it->second;
        ref->nullable = true;
        return ref;
    }
    if (name == "Object")
        return ctx.primitiveTypeRef(PrimitiveType::Object, t.nullable);
    if (PrimitiveType p = primitiveFromName(name); p != PrimitiveType::None)
        return ctx.primitiveTypeRef(p, t.nullable);
    ref->kind = TypeRef::Kind::Named;
    for (const auto& a : t.genericArgs)
        if (a) ref->genericArgs.push_back(typeOf(ctx, *a, args));
    return ref;
}

// The block of a primitive's methods; its `T` is the primitive. `Object` has
// its own reference form in codegen.
std::string_view primitiveBlock(PrimitiveType p) {
    switch (p) {
        case PrimitiveType::String: return "String";
        case PrimitiveType::Char: return "Char";
        case PrimitiveType::Bool: return "Boolean";
        case PrimitiveType::Float:
        case PrimitiveType::Double:
        case PrimitiveType::Decimal: return "Floating";
        case PrimitiveType::None:
        case PrimitiveType::Object: return "";
        default: return "Integer";
    }
}

bool isValueHead(const ast::TypeDecl* d) {
    return d && !d->baseTypes.empty() && d->baseTypes[0]->name &&
           d->baseTypes[0]->name->parts[0] == "Value";
}

// The type whose methods one constructed receiver has. `members` are its
// methods; the two marks below are what every reader of a method symbol asks
// for the receiver's kind (§27.6: by reference or by copy; §27.7.1: identity or
// none), and each symbol carries exactly one of them:
//   * on a type the program declares the method is a MEMBER of that type
//     (`parent` is the type, as for a method it declares itself);
//   * on a built-in type it is outside any declared type, as an EXTENSION
//     method is, and `extensionDecl` names the receiver type.
struct Owner {
    TypeSymbol* members;
    TypeSymbol* declared;
    const ast::ExtensionDecl* extension;
};

void addMethods(SemaContext& ctx, const Owner& owner, const ast::TypeDecl& decl,
                const Args& args) {
    for (const auto& m : decl.members) {
        const auto* md = dynamic_cast<const ast::MethodDecl*>(m.get());
        if (!md) continue;
        auto* ms = ctx.makeBuiltinMethodSymbol<MethodSymbol>();
        ms->name = md->name;
        ms->parent = owner.declared ? owner.declared : owner.members;
        ms->extensionDecl = owner.extension;
        ms->visibility = ast::Visibility::Public;
        for (const ast::Param& p : md->params) {
            auto* ps = ctx.makeBuiltinMethodSymbol<ParameterSymbol>();
            ps->name = p.name;
            ps->modifier = p.modifier;
            ps->resolvedDeclType = typeOf(ctx, *p.type, args);
            ms->params.push_back(ps);
        }
        TypeRef* ret = nullptr;
        if (md->returnType) {
            ret = typeOf(ctx, *md->returnType, args);
        } else {
            ret = ctx.makeTypeRef();
            ret->kind = TypeRef::Kind::Unit;
        }
        ctx.setImportedReturnType(ms, ret, md->returnOwned);
        owner.members->members.push_back(ms);
    }
}

TypeSymbol* makeOwner(SemaContext& ctx, const TypeRef* recv,
                      std::string_view head, const ast::TypeDecl* decl) {
    Owner owner{ctx.makeBuiltinMethodSymbol<TypeSymbol>(), nullptr, nullptr};
    owner.members->name = head;
    owner.members->visibility = ast::Visibility::Public;
    const bool value =
        isValueHead(decl) ||
        (recv->declaration && recv->declaration->isValueBuiltin);
    owner.members->kind =
        value ? ast::TypeDeclKind::Record : ast::TypeDeclKind::Class;
    if (isUserDeclaredTypeSym(recv->declaration))
        owner.declared = recv->declaration;
    else
        owner.extension = ctx.makeSyntheticExtension(recv);
    Args args;
    if (decl) {
        for (std::size_t i = 0; i < decl->genericParams.size(); ++i)
            args[decl->genericParams[i].name] =
                recv->kind == TypeRef::Kind::Primitive
                    ? const_cast<TypeRef*>(recv)
                    : recv->genericArgs[i];
        addMethods(ctx, owner, *decl, args);
        for (const auto& b : decl->baseTypes)
            if (const auto* base =
                    b->name ? declarations().find(b->name->parts[0], 0) : nullptr)
                addMethods(ctx, owner, *base, args);
    }
    addMethods(ctx, owner, *declarations().find("Object", 0), args);
    return owner.members;
}

}  // namespace

const TypeSymbol* builtinMethods(SemaContext& ctx, const TypeRef* recv) {
    if (!recv || (recv->kind != TypeRef::Kind::Named &&
                  recv->kind != TypeRef::Kind::Primitive &&
                  recv->kind != TypeRef::Kind::Function))
        return nullptr;
    const bool user =
        recv->declaration && isUserDeclaredTypeSym(recv->declaration);
    std::string_view head = recv->headName();
    if (recv->declaration)
        head = recv->declaration->name;
    else if (recv->astNode && recv->astNode->name &&
             !recv->astNode->name->parts.empty())
        head = recv->astNode->name->parts.back();
    std::size_t arity = recv->genericArgs.size();
    if (recv->kind == TypeRef::Kind::Primitive) {
        head = primitiveBlock(recv->primitive);
        arity = head == "String" ? 0 : 1;
    }
    const ast::TypeDecl* decl =
        user ? nullptr : declarations().find(head, arity);
    if (!user && !decl && recv->kind != TypeRef::Kind::Function &&
        !common::isBuiltinExceptionName(head))
        return nullptr;

    TypeSymbol* owner = nullptr;
    auto& owners = ctx.builtinMethodOwners()[std::string(head)];
    for (const auto& [type, known] : owners)
        if (typeRefEqual(type, recv)) owner = known;
    if (!owner) {
        owner = makeOwner(ctx, recv, head, decl);
        owners.emplace_back(recv, owner);
    }
    return owner;
}

}  // namespace bezel::sema
