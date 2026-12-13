//! case: s27_8_9700
//! doc: spec
//! section: 27.8
//! title: a type alias may carry a where clause naming its own type parameter
//! rule: The constraint applies to the alias's parameter; uses of the alias must satisfy it.
//! cites: 27.8, 14.2, A.3, 14.1
//! expect: run
//! stdout: s
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe alias_where_declared_param_admitted).
module Conf;
// trace: An alias declaration's production carries the optional generic-constraint list after the aliased type (A.3), so `where E: class` is grammatical on `type A<E> := E`; `class` is a constraint kind the `Constraint` production admits (A.3) and names the non-nullable reference types (14.2). `E` is the alias's own type parameter, so the constraint applies to the alias's parameter and uses of the alias must satisfy it (27.8). The use `A<string>` forms the alias's instantiation by substituting string for the parameter (14.1), the alias body `E` substituting to string, so the bound holds and the value is the string `s`, which the program prints.
type A<E> := E where E: class;

public class Program
  public static method Main()
    var x: A<string> := "s";
    Console.WriteLine(x);
  end Main;
end Program;
