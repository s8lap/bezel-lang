//! case: s14_6_6401
//! doc: spec
//! section: 14.6
//! title: a base clause that names a growing instantiation of its own type is refused
//! rule: every edge must substitute each type parameter of its target with either a
//!   bare type parameter in scope at the source declaration …
//! cites: 14.6
//! expect: reject
//! diagnostic: is substituted with a constructed type containing a type parameter
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program N01,
//!   trimmed to the interface and the class the base clause names. The
//!   declaration Ex<T> requests ISink<Ex<Ex<T>>>, so the edge from Ex's node
//!   to ISink's node substitutes the type parameter T with the constructed type
//!   Ex<Ex<T>>, which nests T inside a larger argument instead of naming it
//!   bare — the growing shape §14.6 refuses at the declaration.
module Conf;

public interface ISink<in T>
  method Put(x: T): string;
end ISink;

public class Ex<T>: ISink<Ex<Ex<T>>>
  public method Put(x: Ex<Ex<T>>): string => "e";
end Ex;

public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
