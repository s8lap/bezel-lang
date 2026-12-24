//! case: s14_5_8683
//! doc: spec
//! section: 14.5
//! title: a collection literal at an extension call is checked against the substituted signature
//! rule: An
//!   argument that contributed no binding — a bare `null`, a collection
//!   literal, and the default value of an omitted optional parameter —
//!   neither blocks inference nor escapes the check: it is checked at the
//!   §22.6 applicability check against the substituted signature, like any
//!   other argument, once the phases above have bound the type parameters its
//!   position names (`null` and an omitted `seed: K? := null` convert to
//!   `string?` once a lambda's return has bound `K` to `string`). A
//!   collection literal there is typed against its substituted parameter type
//!   (§15.4 — `[]` at `extra: Array<K>` is an empty `Array<string>`); if that
//!   type still contains a free type parameter, the literal has no target and
//!   is the usual "cannot infer target type" error (§15.4 *Empty literals*).
//! cites: 14.5, 26.5, 22.6, 5.1
//! expect: reject
//! diagnostic: collection-literal element
//! issue: 8683
//! notes: The
//!   issue's own program (#8683): `xs.E(lambda(v) => v.Age, ["x"])` — the
//!   extension head binds T from the receiver, the lambda binds K := int, and
//!   the literal's element "x" is a string, which is not convertible to int,
//!   so §5.1's element check refuses the call. The static twin of the same
//!   call is rejected the same way. The accepting twin of this program is
//!   s14_5_8684.

module Conf;

public class Box
  public Name: string;
  public Age: int;
  public constructor(n: string, a: int) Name := n; Age := a; end constructor;
end Box;

extension Array<T>
  public method E<K>(key: (T) -> K, extra: Array<K>): string
    return extra[0].ToString();
  end E;
end;

public class Program
  public static method Main()
    var xs: Array<Box> := [new Box("ann", 30), new Box("dan", 35)];
    Console.WriteLine(xs.E(lambda(v) => v.Age, ["x"]));
  end Main;
end Program;
