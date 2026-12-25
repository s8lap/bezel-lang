//! case: s5_1_6605
//! doc: spec
//! section: 5.1
//! title: the inline array converts to its own type
//! rule: identity: every type converts to itself;
//! cites: 5.1, 15.1
//! expect: run
//! stdout: ok
module Conf;
// trace: [3]int converts to [3]int by the identity row; the program prints ok.

public class Program
  public static method Main()
    var ia: [3]int := [1, 2, 3];
    var ia2: [3]int := ia;
    Console.WriteLine("ok");
  end Main;
end Program;
