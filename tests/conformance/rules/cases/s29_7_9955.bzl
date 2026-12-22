//! case: s29_7_9955
//! doc: spec
//! section: 29.7
//! title: a finally that throws during disposal does not cancel the outer finally or using var
//! rule: in reverse order of establishment, exactly as if the body had exited at the suspension point
//! cites: 29.7, 28.10, 31.2
//! expect: run
//! output: outer\ndtor\ncaught fin
//! issue: 11029
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Res
  public constructor() end constructor;
  destructor
    Console.WriteLine("dtor");
  end destructor;
end Res;
public class Program
  static method Boom()
    throw new Exception("fin");
  end Boom;
  static method Gen(): IEnumerable<int>
    using var h := new Res();
    try
      try
        yield return 1;
        yield return 2;
      finally
        Program.Boom();
      end;
    finally
      Console.WriteLine("outer");
    end;
  end Gen;
  static method Once()
    for var v in Program.Gen() do break; end for;
  end Once;
  public static method Main(): int
    try
      Program.Once();
    catch
      x: Exception => Console.WriteLine("caught " + x.Message);
    end try;
    return 0;
  end Main;
end Program;
