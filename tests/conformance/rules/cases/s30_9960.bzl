//! case: s30_9960
//! doc: spec
//! section: 30
//! title: choice pattern binds in an async method survive an await in the arm
//! rule: The compiler transforms an async method's body into a state machine that suspends and resumes at each `await`
//! cites: 30, 30.5
//! expect: run
//! output: 5,2,3 10000000000
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public record Pt(X: int, Y: int, Z: int);
public choice Opt
  Empty,
  Some(P: Pt, L: long);
end Opt;
public class Program
  public static method Show(p: Pt): string => $"{p.X},{p.Y},{p.Z}";
  public static async method Step(i: int): Task<int>
    var c: Opt := Opt.Some(new Pt(i, 2, 3), 10000000000L);
    case c of
      Opt.Some(var p, var l) => do
        await Task.Delay(0);
        Console.WriteLine($"{Show(p)} {l}");
      end,
      _ => Console.WriteLine("no")
    end;
    return 0;
  end Step;
  public static async method Main(): Task<int>
    _ := await Step(5);
    return 0;
  end Main;
end Program;
