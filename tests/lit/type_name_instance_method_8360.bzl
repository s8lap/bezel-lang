// fix #8360 (spec §26.5 rule 2 / §27.6 *No unbound instance-method
// reference*, v0.361): an INSTANCE METHOD reached through a TYPE NAME
// compiled with NO diagnostic — the class spelling `K.Foo()`, the interface
// spelling `I.Foo()`, the alias spellings `IA.Dispose()` and
// `IA.DisposeAsync()`, and the method-reference spelling `Box.Get` (which
// reached codegen and SEGV'd on a null address).
//
// Spec §26.5 rule 2: "Through a type name (§2.7 rule 1) the chain resolves
// against the type's nested types, enum constants and static members,
// declared or inherited — a type parameter's static members being those its
// constraints supply (§11.8) — and a call or read `T.M` that none of them
// supplies names no member and is the same compile error: an instance method
// of the name does not supply it, there being no receiver, and an extension
// does not, extensions having no static-invocation form (rule 4). The
// type-qualified references §27.6 forms over an instance property or an
// extension method (`string.Length`, `IEnumerable<int>.Count`) are
// formations, not such accesses, and are unaffected."
//
// Spec §27.6: "A type-qualified `T.M` reaches what §26.5 rule 2 lets a type
// name reach — a nested type, an enum constant, a static member — or is the
// type-qualified formation above over an instance property or an extension
// method (`string.Length`, `IEnumerable<int>.Count`), the unbound references
// of this section; over an instance METHOD of `T` it names no member, there
// being no receiver, and is §26.5's compile error at the name — `var f :=
// Array<int>.Sort;` and `Array<int>.Sort(a)` alike."
//
// The sibling kinds of the same rule are already refused: the instance FIELD
// through a type name (#9915), the instance PROPERTY (#9870's write, #9811's
// read) and the built-in heads' instance property (#9541). This file is the
// instance METHOD.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M;
public class K
  public method Foo()
    Console.WriteLine("hi");
  end Foo;
end K;
public interface I
  method Foo();
end I;
public interface ID
  method Dispose();
end ID;
public interface IAD
  method DisposeAsync();
end IAD;
type IA := ID;
type IAA := IAD;
public class G<T>
  public method Get(): int => 7;
end G;
public class C
  public static method Main(): int
    K.Foo();
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `K.Foo` through a type name: `Foo` is an instance method, and through a type name only static members are accessed (§26.5 rule 2); an instance method does not supply the name, there being no receiver, and a method is not one of the type-qualified references §27.6 forms (§27.6 *No unbound instance-method reference*). Reach the method through a value of the type
    I.Foo();
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `I.Foo` through a type name: `Foo` is an instance method, and through a type name only static members are accessed (§26.5 rule 2); an instance method does not supply the name, there being no receiver, and a method is not one of the type-qualified references §27.6 forms (§27.6 *No unbound instance-method reference*). Reach the method through a value of the type
    IA.Dispose();
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `ID.Dispose` through a type name: `Dispose` is an instance method, and through a type name only static members are accessed (§26.5 rule 2); an instance method does not supply the name, there being no receiver, and a method is not one of the type-qualified references §27.6 forms (§27.6 *No unbound instance-method reference*). Reach the method through a value of the type
    IAA.DisposeAsync();
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `IAD.DisposeAsync` through a type name: `DisposeAsync` is an instance method, and through a type name only static members are accessed (§26.5 rule 2); an instance method does not supply the name, there being no receiver, and a method is not one of the type-qualified references §27.6 forms (§27.6 *No unbound instance-method reference*). Reach the method through a value of the type
    G<int>.Get();
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `G.Get` through a type name: `Get` is an instance method, and through a type name only static members are accessed (§26.5 rule 2); an instance method does not supply the name, there being no receiver, and a method is not one of the type-qualified references §27.6 forms (§27.6 *No unbound instance-method reference*). Reach the method through a value of the type
    return 0;
  end Main;
end C;
