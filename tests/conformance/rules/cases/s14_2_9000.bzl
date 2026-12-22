//! case: s14_2_9000
//! doc: spec
//! section: 14.2
//! title: a parameter bound to a value parameter satisfies where value at a call
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: run
//! output: a
//! issue: 9981
//! notes: Harvested from the rv-9982 review (probe c01).
module Conf;
public record P(Name: string, Age: int);
public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Fwd<U, T>(x: T): T where T: U where U: value => G.Id<T>(x);
end G;
public class Program
  public static method Main()
    var p := G.Fwd<P, P>(new P("a", 1));
    Console.WriteLine(p.Name);
  end Main;
end Program;
