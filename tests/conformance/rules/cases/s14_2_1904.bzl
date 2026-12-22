//! case: s14_2_1904
//! doc: spec
//! section: 14.2
//! title: every class satisfies where T: IDisposable without listing it
//! rule: every class conforms to `IDisposable` without listing it
//! cites: 14.2, 28.2
//! expect: run
//! stdout: ok
//! issue: 10726
module Conf;

public class Plain
  public N: int := 1;
end Plain;

public class Box<T> where T: IDisposable
end Box;

public class Program
  public static method Main()
    using var b := new Box<Plain>();
    Console.WriteLine("ok");
  end Main;
end Program;
