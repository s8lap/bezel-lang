//! case: s14_2_9727
//! doc: spec
//! section: 14.2
//! title: two constraints in one where clause are separated by a comma
//! rule: GenericConstraints ::= "where" Identifier ":" Constraint ("," Constraint)* ","?
//! cites: 14.2, A.3
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe where_combined_constraints_admitted).
module Conf;
// trace: The constraint list's production is `"where" Identifier ":" Constraint ("," Constraint)* ","?` (A.3), so the comma after `class` separates a second constraint from the first rather than ending the clause; `IDisposable` is a type the `Constraint` production admits (A.3) and is a class-or-interface bound, which implies a non-null T (14.2). `E` is the declaration's own type parameter, so the clause constrains it and nothing else. The program runs and prints `ok`.
public interface IFoo<E>
  where E: class, IDisposable
end IFoo;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
