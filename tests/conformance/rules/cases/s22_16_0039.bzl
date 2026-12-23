//! case: s22_16_0039
//! doc: spec
//! section: 22.16
//! title: an `async` method inherits a `requires` clause and checks it at the call
//! rule: An inherited `requires` is admitted on an `async` method and evaluates in its
//!   synchronous prefix.
//! cites: 22.16
//! expect: run
//! output: 3
//!   violation
//! issue: 11082
module Conf;

public interface IStore
  method Load(id: int): Task<int>
    requires(id > 0);
end IStore;

public class Store: IStore
  public async method Load(id: int): Task<int> => id;
end Store;

public class Program
  public static async method Main(): Task
    using var s := new Store();
    Console.WriteLine(await s.Load(3));
    var zero := 0;
    try
      using var t := s.Load(zero);
      Console.WriteLine("no violation at the call");
    catch
      ContractViolationException => Console.WriteLine("violation")
    end;
  end Main;
end Program;
