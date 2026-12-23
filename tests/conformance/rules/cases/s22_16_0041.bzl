//! case: s22_16_0041
//! doc: spec
//! section: 22.16
//! title: the error is at the class when the `async` method is inherited from a base class
//! rule: The error is at the method, or at the class that lists the interface where the method
//!   satisfying the member is inherited from a base class.
//! cites: 22.16
//! expect: reject
//! diagnostic: ensures
//! issue: 11265
module Conf;

public interface IStore
  method Load(id: int): Task<int>
    ensures(id > 0);
end IStore;

public class Base
  public async method Load(id: int): Task<int> => id;
end Base;

public class Store: Base, IStore
end Store;

public class Program
  public static async method Main(): Task
    using var s := new Store();
    Console.WriteLine(await s.Load(3));
  end Main;
end Program;
