//! case: s27_8_9701
//! doc: spec
//! section: 27.8
//! title: a use of an alias whose own where clause names the reference types is refused for an int
//! rule: The constraint applies to the alias's parameter; uses of the alias must satisfy it.
//! cites: 27.8, 14.2, A.3, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe battery2/m27_8_9700_bad). The
//!   accepting twin s27_8_9700 is the same program with A<string>.
module Conf;
// trace: An alias declaration's production carries the optional generic-constraint list after the aliased type (A.3), so
// `where E: class` is grammatical on `type A<E> := E`; `class` is a constraint kind the Constraint production admits
// (A.3) and names the non-nullable reference types (14.2). `E` is the alias's own type parameter, so the constraint
// applies to the alias's parameter and uses of the alias must satisfy it (27.8): the use `A<int>` forms the alias's
// instantiation by substituting int for the parameter (14.1), and int is not one of the non-nullable reference types, so
// the use fails the alias's own constraint and the one error is at that use. The accepting twin s27_8_9700 is the same
// program with `A<string>`, which the constraint admits.
type A<E> := E where E: class;

public class Program
  public static method Main(): int
    var x: A<int> := 3;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
