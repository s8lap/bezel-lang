//! case: s9_2_0038
//! doc: spec
//! section: 9.2
//! title: new T() at a record with initializers is default(T) in a generic body
//! rule: `default(R)` runs no initializer, and neither does `new T()` in a generic body at a value-type substitution, which is `default(T)`
//! cites: 9.2, 14.2
//! expect: run
//! stdout: 0
//! issue: 10300
module Conf;

public record Limits
  public Retries: int := 3;
end Limits;

public class Program
  static method Make<T>(): T where T: value, new()
    return new T();
  end Make;

  public static method Main()
    Console.WriteLine(Make<Limits>().Retries);
  end Main;
end Program;
