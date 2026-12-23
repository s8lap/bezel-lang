//! case: s22_16_0036
//! doc: spec
//! section: 22.16
//! title: an `async` method may not implement an interface member with an `ensures` clause
//! rule: An `async` method that inherits an `ensures` clause is a compile error, and so is an
//!   iterator method, `async` or not, that inherits any clause.
//! cites: 22.16
//! expect: reject
//! diagnostic: ensures
//! issue: 11265
module Conf;

public interface IStore
  method Load(id: int): Task<int>
    ensures(id > 0);
end IStore;

public class Store: IStore
  public async method Load(id: int): Task<int> => id;
end Store;

public class Program
  public static async method Main(): Task
    using var s := new Store();
    Console.WriteLine(await s.Load(3));
  end Main;
end Program;
