//! case: s30_11_0017
//! doc: spec
//! section: 30.11
//! title: returning a parameter source's Task from a Task-returning method is a borrow return and is rejected
//! rule: Returning a borrow — a bare field or property read, a plain parameter, a captured binding — is a compile error
//! cites: 30.11, 28.3
//! expect: reject
//! diagnostic: a borrow may not be returned through
//! issue: 8616
module Conf;

import System.Threading;

public class Program
  public static method Pick(tcs: TaskCompletionSource<int>): Task<int>
    return tcs.Task;
  end Pick;

  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
