//! case: s5_1_6604
//! doc: spec
//! section: 5.1
//! title: the span view converts to its own type
//! rule: identity: every type converts to itself;
//! cites: 5.1, 4.15
//! expect: run
//! stdout: ok
module Conf;
// trace: ArraySpan<int> converts to itself by the identity row; the program prints ok.
import System.Collections.Generic;

public class Program
  public static method Main()
    var a: Array<int> := [1, 2, 3];
    var s: ArraySpan<int> := a.AsSpan();
    var s2: ArraySpan<int> := s;
    Console.WriteLine("ok");
  end Main;
end Program;
