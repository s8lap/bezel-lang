//! case: s14_2_9106
//! doc: spec
//! section: 14.2
//! title: a bound that names an unconstrained type parameter does not guarantee value
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! expect: reject
//! diagnostic: where T: value
module Conf;

public record P(Name: string);
public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Fwd<U, T>(x: T): T where T: U => G.Id<T>(x);
end G;
public class Program
  public static method Main()
    Console.WriteLine("x");
  end Main;
end Program;
