//! case: s14_2_9005
//! doc: spec
//! section: 14.2
//! title: a bound on the other parameter does not make a parameter a value type
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: reject
//! diagnostic: value
//! notes: Harvested from the rv-9982 review (probe c04).
module Conf;
public record P(Name: string, Age: int);
public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Fwd<U, T>(x: U): U where T: U where T: value => G.Id<U>(x);
end G;
public class Program
  public static method Main()
    Console.WriteLine("x");
  end Main;
end Program;
