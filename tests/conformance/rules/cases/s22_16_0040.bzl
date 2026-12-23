//! case: s22_16_0040
//! doc: spec
//! section: 22.16
//! title: a method that is not `async` implements a `Task`-returning member with an `ensures` clause
//! rule: A method that is not `async` may return a `Task` and implement a member with an
//!   `ensures` clause.
//! cites: 22.16
//! expect: run
//! output: 3
module Conf;

public interface IStore
  method Load(id: int): Task<int>
    ensures(id > 0);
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
