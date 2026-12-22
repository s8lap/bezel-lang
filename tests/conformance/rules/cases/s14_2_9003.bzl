//! case: s14_2_9003
//! doc: spec
//! section: 14.2
//! title: an extension block bound chain to value satisfies where value
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every
//!   substitution they admit, as a matter of language rule
//! cites: 14.2, 26.4
//! expect: run
//! output: a
//! issue: 9981
//! notes: Harvested from the rv-9982 review (probe c14).
module Conf;
public record P(Name: string, Age: int);
public class Holder<A, B>(a: A) where A: B
  public property V: A := a;
end Holder;
extension Holder<X, Y> where X: Y where Y: value
  public method Go(x: X): X => G.Id<X>(x);
end;
public class G
  public static method Id<T>(x: T): T where T: value => x;
end G;
public class Program
  public static method Main()
    using var h := new Holder<P, P>(new P("a", 1));
    Console.WriteLine(h.Go(new P("a", 1)).Name);
  end Main;
end Program;
