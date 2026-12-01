//! case: l4_19_9904
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray<R> over a record holding only an int field is admitted
//! rule: `T` is restricted by the compiler to **sendable value types and `string`**
//! cites: 4.19, 30.14, 3.6
//! expect: run
//! output: 1
//! issue: 9238
//! notes: Accepting twin of the previous case: the same record with the function-typed field replaced by
//!   an int, so every field is sendable. Harvested from the #9238 review (rev-c13m15).
module Conf;

public record R(F: int);

public class Program
  public static method Main()
    using var a := new Array<R>();
    a.Add(new R(1));
    using var z := FrozenArray<R>.From(a);
    Console.WriteLine(z.Length);
  end Main;
end Program;
