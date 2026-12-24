//! case: s12_7_0082
//! doc: spec
//! section: 12.7
//! title: a type test uses no variance over a value type argument or against the nullable view
//! rule: a class that lists `IProducer<int>` is not an `IProducer<Object>`, and one that lists
//!   `IProducer<string?>` is not an `IProducer<string>`.
//! cites: 12.7, 12.9
//! expect: run
//! output: True
//!   False
//!   True
//!   False
//!   True
//! issue: 10987
module Conf;

public class Animal
end Animal;

public interface IProducer<out T>
  method Make(): T;
end IProducer;

public class Numbers: IProducer<int>
  public method Make(): int => 1;
end Numbers;

public class Words: IProducer<string?>
  public method Make(): string? => null;
end Words;

public class Program
  public static method Main()
    using var n := new Numbers();
    using var w := new Words();
    var a: Object := n;
    var b: Object := w;
    Console.WriteLine(a is IProducer<int>);
    Console.WriteLine(a is IProducer<Object>);
    Console.WriteLine(b is IProducer<string?>);
    Console.WriteLine(b is IProducer<string>);
    Console.WriteLine(b is IProducer<Object?>);
  end Main;
end Program;
