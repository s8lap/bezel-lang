//! case: s1_4_0010
//! doc: spec
//! section: 1.4
//! title: a reserved word used as a lambda parameter name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, A.7
//! expect: reject
//! diagnostic: reserved word
//! notes: Harvested from the #9971 review (rev-m09m13, probe cand_s1_4_lambda_reserved_name, with `class`
//!   in place of `out` so that no modifier reading of the word competes). `class` is unconditionally
//!   reserved (B.1) and is not a contextual keyword (B.2). The lambda parameter name slot is an
//!   Identifier (A.7 LambdaParam), so the word cannot occupy it. The twin whose names are contextual
//!   keywords compiles: s1_4_0012.
module Conf;

public class Program
  public static method Main()
    var f := lambda(class: int) => 1;
    Console.WriteLine(f(0));
  end Main;
end Program;
