//! case: s5_1_9939
//! doc: spec
//! section: 5.1
//! title: a TextReader is not implicitly converted to the int a method returns
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 21.7
//! expect: reject
//! diagnostic: implicitly
//! issue: 10024
//! notes: Harvested from the #10024 review (rev-c20, probe b_stdlib_ref_type_reject_sites, the
//!   return site; written fresh from 5.1). A `return e` converts e to the declared return type under
//!   5.1; TextReader (stdlib 7.4) is a class and no row of 5.1 converts a class to int.
//!   Admitting twin: s5_1_9941.
module Conf;
// trace: the method returns int and x is a TextReader; `return x` needs TextReader -> int, which 5.1
// trace: does not give, so the return is rejected at that line
import System.IO;

public class Program
  public static method C(x: TextReader): int
    return x;
  end C;

  public static method Main()
  end Main;
end Program;
