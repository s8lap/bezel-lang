//! case: l4_19_9903
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray<R> over a record holding a function-typed field is rejected
//! rule: `T` is restricted by the compiler to **sendable value types and `string`**
//! cites: 4.19, 30.14, 3.6
//! expect: reject
//! diagnostic: sendable
//! issue: 9238
//! notes: Sendability per §30.14: a record is sendable iff every field's type is sendable, and function-
//!   typed values are never sendable. A record is a value type, but a function-typed field makes it
//!   non-sendable, so the element is not a sendable value type. Accepting twin: the next case (the
//!   field is an int). Harvested from the #9238 review (rev-c13m15).
module Conf;

public record R(F: (int) -> int);

public class Program
  public static method Main()
    using var a := new Array<R>();
    using var z := FrozenArray<R>.From(a);
    Console.WriteLine(z.Length);
  end Main;
end Program;
