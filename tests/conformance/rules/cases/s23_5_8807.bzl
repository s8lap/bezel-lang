//! case: s23_5_8807
//! doc: spec
//! section: 23.5
//! title: move of a built-in property read into a local is rejected
//! rule: accessor read faces are lend-only; transfer-out is a method — a getter never transfers
//!   ownership out
//! cites: 23.5, 31.4
//! expect: reject
//! diagnostic: property
//! issue: 10901
module Conf;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    using var c := move e.CauseChain;
    Console.WriteLine(c.Count);
    return 0;
  end Main;
end Program;
