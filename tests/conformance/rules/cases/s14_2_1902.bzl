//! case: s14_2_1902
//! doc: spec
//! section: 14.2
//! title: a class that does not list IAsyncDisposable does not convert to it
//! rule: `IDisposable` is the only interface a class conforms to unlisted: to an interface that extends it (`IAsyncDisposable`, `IEnumerator<T>`), a class ... conforms only by listing it or by inheriting from a class that does
//! cites: 14.2, 5.1, 28.12
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10726
module Conf;

public class Plain
  public N: int := 1;
end Plain;

public class Program
  public static method Main()
    using var p := new Plain();
    var a: IAsyncDisposable := p;
    Console.WriteLine(p.N);
  end Main;
end Program;
