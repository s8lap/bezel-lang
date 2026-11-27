//! case: s2_7_9701
//! doc: spec
//! section: 2.7
//! title: a static method called through a nested type's qualified name resolves against the nested type
//! rule: the rest of the chain resolves against that type's members, declared or inherited
//! cites: 2.7, 11.6, 22.12
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9651 review (r43-rev-c149-9651, probe nested_dot). `O.In.S(1)`: `O` resolves
//!   to a type, `In` to its nested type, and `S` to a static member of that nested type. Control for
//!   the `?.` static-through-instance refusal: a nested type-name chain is a type receiver.
module Conf;

public class O
  public record In(V: int)
    public static method S(x: int): int => x;
  end In;
end O;

public class Program
  public static method Main(): int
    Console.WriteLine(O.In.S(1));
    return 0;
  end Main;
end Program;
