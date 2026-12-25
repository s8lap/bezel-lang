//! case: s15_4_7027
//! doc: spec
//! section: 15.4
//! title: two collection literals compared with `=` have no target type
//! rule: A collection literal has no standalone type. It is well-typed only in a
//!   context that provides the target type: a type annotation, or the parameter type of
//!   a method call. ... A collection literal in a position where no target type is
//!   determinable is a compile error:
//! cites: 15.4, 25.2
//! expect: reject
//! diagnostic: determinable target type
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (eq_two_literals). Neither operand names an operator overload, so no
//!   parameter type supplies the target the literal needs, and the literal is
//!   a compile error.
module Conf;
import System;
public class Program
  public static method Main(): int
    if [1] = [1] then Console.WriteLine("y"); end if;
    return 0;
  end Main;
end Program;
