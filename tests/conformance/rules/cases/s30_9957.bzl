//! case: s30_9957
//! doc: spec
//! section: 30
//! title: a using local in an async method survives an await and is disposed at scope end
//! rule: The compiler transforms an async method's body into a state machine that suspends and resumes at each `await`
//! cites: 30, 30.5
//! expect: run
//! output: 5\n~5
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Res(a: int)
  public readonly property A: int := a;
  destructor
    Console.WriteLine($"~{A}");
  end destructor;
end Res;
public class Program
  public static async method Step(i: int): Task<int>
    using var r := new Res(i);
    await Task.Delay(0);
    Console.WriteLine(r.A);
    return 0;
  end Step;
  public static async method Main(): Task<int>
    _ := await Step(5);
    return 0;
  end Main;
end Program;
