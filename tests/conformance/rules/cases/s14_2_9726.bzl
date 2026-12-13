//! case: s14_2_9726
//! doc: spec
//! section: 14.2
//! title: a where clause naming the declaration's own type parameter is admitted
//! rule: InterfaceDecl   ::= Visibility? "interface" Identifier GenericParams?
//!   Inheritance?
//!   GenericConstraints*
//!   InterfaceMember* "end" Identifier? ";"
//! cites: 14.2, 11.2, A.3
//! expect: run
//! stdout: ok
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe where_declared_param_admitted).
module Conf;
// trace: An interface declaration's production carries the optional generic-constraint list after its inheritance clause (A.3), so `where E: class` is grammatical on `interface IFoo<E>`; `class` is one of the constraint kinds the `Constraint` production admits (A.3) and names the non-nullable reference types (14.2). `E` is a type parameter of the declaration that names it, so the clause constrains that parameter and nothing else. `IUse` extends IFoo<string> and `string` is a non-nullable reference type, so the constraint is satisfied at that instantiation (14.2). The program runs and prints `ok`.
public interface IFoo<E>
  where E: class
end IFoo;

public interface IUse: IFoo<string>
end IUse;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
