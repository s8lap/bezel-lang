//! case: s14_2_9002
//! doc: spec
//! section: 14.2
//! title: a method parameter bound to a value class parameter satisfies where value
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: run
//! output: a
//! issue: 9981
//! notes: Harvested from the rv-9982 review (probe c10).
module Conf;
public record P(Name: string, Age: int);
public class H<U> where U: value
  public method Go<T>(x: T): T where T: U => G.Id<T>(x);
end H;
public class G
  public static method Id<T>(x: T): T where T: value => x;
end G;
public class Program
  public static method Main()
    using var h := new H<P>();
    Console.WriteLine(h.Go<P>(new P("a", 1)).Name);
  end Main;
end Program;
