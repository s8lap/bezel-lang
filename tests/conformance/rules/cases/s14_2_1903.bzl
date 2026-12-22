//! case: s14_2_1903
//! doc: spec
//! section: 14.2
//! title: a class that does not list IEnumerator<int> does not satisfy a bound naming it
//! rule: `IDisposable` is the only interface a class conforms to unlisted: to an interface that extends it (`IAsyncDisposable`, `IEnumerator<T>`), a class ... conforms only by listing it or by inheriting from a class that does
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10726
module Conf;

public class Plain
  public N: int := 1;
end Plain;

public class Box<T> where T: IEnumerator<int>
end Box;

public class Program
  public static method Main()
    using var b := new Box<Plain>();
    Console.WriteLine("no");
  end Main;
end Program;
