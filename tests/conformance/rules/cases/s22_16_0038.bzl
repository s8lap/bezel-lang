//! case: s22_16_0038
//! doc: spec
//! section: 22.16
//! title: an iterator method may not implement an interface member with a `requires` clause
//! rule: An `async` method that inherits an `ensures` clause is a compile error, and so is an
//!   iterator method, `async` or not, that inherits any clause.
//! cites: 22.16
//! expect: reject
//! diagnostic: requires
//! issue: 11265
module Conf;

public interface ISource
  method Items(n: int): IEnumerable<int>
    requires(n > 0);
end ISource;

public class Source: ISource
  public method Items(n: int): IEnumerable<int>
    yield return n;
  end Items;
end Source;

public class Program
  public static method Main()
    using var s := new Source();
    for var x in s.Items(2) do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
