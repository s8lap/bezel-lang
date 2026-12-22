//! case: s30_9958
//! doc: spec
//! section: 30
//! title: an out using variable in an async method survives an await and is disposed after it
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
    var s := new OwningStack<Res>();
    s.Push(new Res(i));
    if s.TryPop(out using var r) then
      await Task.Delay(0);
      Console.WriteLine(r.A);
    end;
    s.Dispose();
    return 0;
  end Step;
  public static async method Main(): Task<int>
    _ := await Step(5);
    return 0;
  end Main;
end Program;
