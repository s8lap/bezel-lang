//! case: s12_5_9210
//! doc: spec
//! section: 12.5
//! title: an abstract class may leave an imported internal abstract member unimplemented
//! rule: `abstract` on a class permits abstract members and forbids direct instantiation.
//! cites: 12.5, 12.1
//! expect: run
//! output: ok
//! issue: 10920
//! notes: rv-10839 probe x13, reduced.
module App;
import System;
import Lib;
public abstract class D: AbsI
end D;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
