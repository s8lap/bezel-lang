//! case: l4_19_9906
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray over a generic value record of sendable components is admitted
//! rule: `T` is restricted by the compiler to **sendable value types and `string`**
//! cites: 4.19, 30.14, 3.6
//! expect: run
//! output: 1
//! issue: 9238
//! notes: A record instantiated at int and string is a value type whose every field is sendable (§30.14),
//!   so it is an eligible element. The false rejection of a generic value record was the #9238
//!   follow-up. Harvested from the #9238 review (rev-c13m15, probe n20).
module Conf;

public record Pair<A, B>(L: A, R: B);

public class Program
  public static method Main()
    using var a := new Array<Pair<int, string>>();
    a.Add(new Pair<int, string>(1, "x"));
    using var z := FrozenArray<Pair<int, string>>.From(a);
    Console.WriteLine(z.Length);
  end Main;
end Program;
