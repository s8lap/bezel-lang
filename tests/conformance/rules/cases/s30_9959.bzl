//! case: s30_9959
//! doc: spec
//! section: 30
//! title: record destructuring binds in an async method survive an await in the arm
//! rule: The compiler transforms an async method's body into a state machine that suspends and resumes at each `await`
//! cites: 30, 30.5
//! expect: run
//! output: 5,2,3
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public record Pt(X: int, Y: int, Z: int);
public class Program
  public static async method Step(i: int): Task<int>
    case new Pt(i, 2, 3) of
      Pt(var x, var y, var z) => do
        await Task.Delay(0);
        Console.WriteLine($"{x},{y},{z}");
      end
    end;
    return 0;
  end Step;
  public static async method Main(): Task<int>
    _ := await Step(5);
    return 0;
  end Main;
end Program;
