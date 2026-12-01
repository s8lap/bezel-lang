// fix #9915 (spec §26.5 rule 2 / §27.6, v0.361): a read or a write of an
// INSTANCE FIELD through a USER type name (`Box.field`, `Box.field := 3`)
// compiled, and codegen degraded the access: the read became a zero value
// (the `internal:` #2434 warning) and the write was DROPPED (the `internal:`
// #4045 warning) — and the increment spelling printed NOTHING at all.
//
// Spec §26.5 rule 2: "Through a type name (§2.7 rule 1) the chain resolves
// against the type's nested types, enum constants and static members,
// declared or inherited — and a call or read `T.M` that none of them supplies
// names no member and is the same compile error: an instance method of the
// name does not supply it, there being no receiver, and an extension does
// not, extensions having no static-invocation form (rule 4). The
// type-qualified references §27.6 forms over an instance property or an
// extension method (`string.Length`, `IEnumerable<int>.Count`) are
// formations, not such accesses, and are unaffected."
//
// A FIELD is none of §26.5 rule 2's three (nested types, enum constants,
// static members), and §27.6's exemption names an instance PROPERTY (and an
// extension method), not a field — so neither the read nor the write is a
// formation and both are compile errors at the name.
//
// The instance-PROPERTY sibling is #9870 (`Box.Size := 3`); this file is the
// FIELD half.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M;
class Box
  public field: int;
end Box;
class G<T>
  public field: int;
end G;
class C
  public static method Main(): int
    var x := Box.field;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `Box.field` through a type name: `field` is an instance field, and through a type name only static members are accessed (§26.5 rule 2); a field is not one of the type-qualified references §27.6 forms. Access the field through a value of the type
    Box.field := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `Box.field` through a type name: `field` is an instance field, and through a type name only static members are accessed (§26.5 rule 2); a field is not one of the type-qualified references §27.6 forms. Access the field through a value of the type
    Box.field += 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `Box.field` through a type name: `field` is an instance field, and through a type name only static members are accessed (§26.5 rule 2); a field is not one of the type-qualified references §27.6 forms. Access the field through a value of the type
    Box.field++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `Box.field` through a type name: `field` is an instance field, and through a type name only static members are accessed (§26.5 rule 2); a field is not one of the type-qualified references §27.6 forms. Access the field through a value of the type
    var y := G<int>.field;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `G.field` through a type name: `field` is an instance field, and through a type name only static members are accessed (§26.5 rule 2); a field is not one of the type-qualified references §27.6 forms. Access the field through a value of the type
    G<int>.field := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot access `G.field` through a type name: `field` is an instance field, and through a type name only static members are accessed (§26.5 rule 2); a field is not one of the type-qualified references §27.6 forms. Access the field through a value of the type
    return 0;
  end Main;
end C;
