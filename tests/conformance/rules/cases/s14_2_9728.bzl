//! case: s14_2_9728
//! doc: spec
//! section: 14.2
//! title: an inheritance clause before a where clause is admitted on an interface
//! rule: InterfaceDecl   ::= Visibility? "interface" Identifier GenericParams?
//!   Inheritance?
//!   GenericConstraints*
//!   InterfaceMember* "end" Identifier? ";"
//! cites: 14.2, 11.2, A.3
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe base_list_before_where_admitted).
module Conf;
// trace: An interface declaration's production puts the optional inheritance clause before the optional generic-constraint list (A.3), so `: IDisposable` followed by `where E: class` is the grammar's order; `class` is a constraint kind the `Constraint` production admits (A.3) and names the non-nullable reference types (14.2). `E` is the declaration's own type parameter, so the clause constrains it and nothing else. The program runs and prints `ok`.
public interface IFoo<E>: IDisposable
  where E: class
end IFoo;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
