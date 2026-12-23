//! case: s22_16_0042
//! doc: spec
//! section: 22.16
//! title: `result` in the `ensures` clause of a `Task<int>` member is the task, not an `int`
//! rule: There `result` is the task, since its type is the declared return type, so a clause
//!   such as `ensures(result > 0)` on a member returning `Task<int>` is a type error at its
//!   declaration.
//! cites: 22.16
//! expect: reject
//! diagnostic: Task<int>
//! issue: 11265
module Conf;

public interface IStore
  method Load(id: int): Task<int>
    ensures(result > 0);
end IStore;

public class Store: IStore
  public method Load(id: int): Task<int> => Task.FromResult<int>(id);
end Store;

public class Program
  public static async method Main(): Task
    using var s := new Store();
    Console.WriteLine(await s.Load(3));
  end Main;
end Program;
