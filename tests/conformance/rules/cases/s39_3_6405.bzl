//! case: s39_3_6405
//! doc: spec
//! section: 39.3
//! title: a query over a closure reads the captured variable where it is enumerated
//! rule: its invocation after the kill is a use of the variable under this rule's first
//!   sentence, and a reassignment between the kill and the invocation lifts it as it lifts
//!   any other read of the variable
//! cites: 39.3, 29.11
//! expect: run
//! stdout: 2
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    var item := new R(1);
    var limit := lambda(): int => item.N;
    var numbers: Array<int> := [3, 1, 2];
    item.Dispose();
    using var above := numbers.Where(lambda(a) => a > limit());
    item := new R(1);
    Console.WriteLine(above.Count());
  end Main;
end Program;
