//! case: s14_2_9729
//! doc: spec
//! section: 14.2
//! title: a type argument that fails the declaration's class constraint is refused
//! rule: `where T: class` | Non-nullable reference types only — classes (including `Array<T>`,
//!   `OwningArray<T>`, and other heap collection types), interfaces, `string`, function types.
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: does not satisfy the constraint `where E: class`
//! notes: Harvested from the #10636/#10637 review (r46-rev-m162, probe where_declared_param_constraint_still_enforced).
module Conf;
// trace: `where E: class` accepts non-nullable reference types only — classes, interfaces, `string` and function types (14.2). `int` is a value type and not among them, so `int` does not satisfy the constraint and the instantiation `IFoo<int>` named by IUse's inheritance clause is refused at that site. The accepting twin is s14_2_9730, which instantiates the same interface with a reference type.
public interface IFoo<E> where E: class
end IFoo;
public interface IUse: IFoo<int> end IUse;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
