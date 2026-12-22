//! case: s30_11_0018
//! doc: spec
//! section: 30.11
//! title: returning the Task of an owned-field source from a Task-returning method of the owner is rejected
//! rule: a stored frame is re-exposed through a property, field, or collection slot, whose reads are borrows of their storage
//! cites: 30.11, 28.3
//! expect: reject
//! diagnostic: a borrow may not be returned through
//! issue: 8616
module Conf;

import System.Threading;

public class Holder
  public owned Src: TaskCompletionSource<int> := new TaskCompletionSource<int>();

  public method Pending(): Task<int>
    return Src.Task;
  end Pending;
end Holder;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
