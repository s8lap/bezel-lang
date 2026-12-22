//! case: s14_2_9001
//! doc: spec
//! section: 14.2
//! title: a class parameter bound to a value parameter satisfies where value in a member
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: run
//! output: a
//! issue: 9981
//! notes: Harvested from the rv-9982 review (probe c09).
module Conf;
public record P(Name: string, Age: int);
public class H<U, T> where T: U where U: value
  public method Go(x: T): T => G.Id<T>(x);
end H;
public class G
  public static method Id<T>(x: T): T where T: value => x;
end G;
public class Program
  public static method Main()
    using var h := new H<P, P>();
    Console.WriteLine(h.Go(new P("a", 1)).Name);
  end Main;
end Program;
