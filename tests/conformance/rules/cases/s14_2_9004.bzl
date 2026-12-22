//! case: s14_2_9004
//! doc: spec
//! section: 14.2
//! title: a parameter bound to a value parameter satisfies where value at a construction
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: run
//! output: 3
//! notes: Harvested from the rv-9982 review (probe c15).
module Conf;
public record P(Name: string, Age: int);
public class VB<T> where T: value
end VB;
public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Fwd<U, T>(x: T): int where T: U where U: value
    using var v := new VB<T>();
    return 3;
  end Fwd;
end G;
public class Program
  public static method Main()
    Console.WriteLine(G.Fwd<P, P>(new P("a", 1)));
  end Main;
end Program;
