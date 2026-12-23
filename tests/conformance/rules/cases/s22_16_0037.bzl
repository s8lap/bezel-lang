//! case: s22_16_0037
//! doc: spec
//! section: 22.16
//! title: an `async` override may not override a member with an `ensures` clause
//! rule: An `async` method that inherits an `ensures` clause is a compile error, and so is an
//!   iterator method, `async` or not, that inherits any clause.
//! cites: 22.16
//! expect: reject
//! diagnostic: ensures
//! issue: 11265
module Conf;

public abstract class Store
  public abstract method Load(id: int): Task<int>
    ensures(id > 0);
end Store;

public class Memory: Store
  public async override method Load(id: int): Task<int> => id;
end Memory;

public class Program
  public static async method Main(): Task
    using var s := new Memory();
    Console.WriteLine(await s.Load(3));
  end Main;
end Program;
