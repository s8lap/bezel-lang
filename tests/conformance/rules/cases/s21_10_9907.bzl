//! case: s21_10_9907
//! doc: spec
//! section: 21.10
//! title: a local enum declaration is not an expression and is rejected inside parentheses
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is
//! cites: A.6
//! expect: reject
//! diagnostic: enum
//! issue: 10144
module Conf;

public class Program
  public static method Main(): int
    var z := (enum K A, B; end K;);
    return 0;
  end Main;
end Program;
