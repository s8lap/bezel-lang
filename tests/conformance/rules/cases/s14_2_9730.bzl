//! case: s14_2_9730
//! doc: spec
//! section: 14.2
//! title: a reference type satisfies a declaration's class constraint
//! rule: `where T: class` | Non-nullable reference types only — classes (including `Array<T>`,
//!   `OwningArray<T>`, and other heap collection types), interfaces, `string`, function types.
//! cites: 14.2, 11.2
//! expect: run
//! stdout: ok
//! notes: Accepting twin of s14_2_9729 (harvested from the #10636/#10637 review, r46-rev-m162, probe where_declared_param_constraint_still_enforced): the same declaration instantiated with a type the constraint admits.
module Conf;
// trace: `where E: class` accepts non-nullable reference types only — classes, interfaces, `string` and function types (14.2). `string` is one of them, so the instantiation `IFoo<string>` named by IUse's inheritance clause satisfies the constraint and is admitted at that site. The program runs and prints `ok`.
public interface IFoo<E> where E: class
end IFoo;
public interface IUse: IFoo<string> end IUse;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
