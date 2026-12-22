//! case: s14_2_9105
//! doc: spec
//! section: 14.2
//! title: a nullable argument over a chain to a value bound does not satisfy where T: value
//! rule: **`value` requires a non-nullable value type.**
//! expect: reject
//! diagnostic: where T: value
module Conf;

public record P(Name: string);
public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Fwd<U, T>(x: T?): T? where T: U where U: value => G.Id<T?>(x);
end G;
public class Program
  public static method Main()
    Console.WriteLine("x");
  end Main;
end Program;
