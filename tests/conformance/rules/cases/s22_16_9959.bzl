//! case: s22_16_9959
//! doc: spec
//! section: 22.16
//! title: a false requires on an async method raises at the call expression, before the task is awaited
//! rule: A `requires` on an `async` method evaluates in the synchronous prefix
//! cites: 22.16, 30.1
//! expect: run
//! output: violated\nend
//! issue: 11082
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Program
  static async method Half(n: int): Task<int>
    requires(n > 0)
    return n;
  end Half;
  public static async method Main(): Task<int>
    try
      using var t := Program.Half(-1);
      Console.WriteLine("called");
    catch
      ContractViolationException => Console.WriteLine("violated");
    end;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
