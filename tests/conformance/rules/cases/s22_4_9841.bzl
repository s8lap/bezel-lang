//! case: s22_4_9841
//! doc: spec
//! section: 22.4
//! title: a while TryPop out var reads each popped string in turn
//! rule: The variable's scope is the enclosing block, from the call onward. It is in
//!   scope in both branches of any surrounding `if` and after the call.
//! cites: 7.9
//! expect: run
//! output: key2
//!   key1
//! notes: rv-11050 corpus-candidates/while_trypop_recipient
module Conf;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    using var s := new Stack<string>(); s.Push($"key{1}"); s.Push($"key{2}"); while s.TryPop(out var r) do Console.WriteLine(r); end;
    return 0;
  end Main;
end Program;
