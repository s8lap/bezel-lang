//! case: s22_3_7021
//! doc: spec
//! section: 22.3
//! title: a `ref` argument of type int is rejected where the function value's referent is long
//! rule: The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3
//! expect: reject
//! diagnostic: referent
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row i05). The parameter
//!   aliases the caller's location, so no implicit conversion is admitted, not
//!   even the widening an ordinary by-value argument would take. The accepting
//!   twin is s22_3_7022, the same value at a matching referent type.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: long) => do x := x + 1L; return x; end;
    var a: int := 7;
    Console.WriteLine(g(ref a).ToString());
    return 0;
  end Main;
end Program;
