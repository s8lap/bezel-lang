//! case: s12_1_9971
//! doc: spec
//! section: 12.1
//! title: a built-in Stream member is overridden below an imported subclass of Stream
//! rule: An override matches a base member it can see.
//! cites: 12.1
//! expect: run
//! output: ok
//! notes: Moved from the cross-module gtest control of #10848.
module App;
import System;
import Lib;
public abstract class D: Src
  public override property CanRead: bool => true;
  public override method Flush() end Flush;
end D;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
