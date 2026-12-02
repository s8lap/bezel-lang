//! case: l6_8_9907
//! doc: stdlib
//! section: 6.8
//! title: a lambda entry that produces a fresh Mutex binds the owned result row
//! rule: public static method Spawn<R>(entry: () -> owned R): owned
//!   OwningTask<R>
//! cites: 6.8, 28.3
//! expect: run
//! output: 3
//! issue: 10137
module Conf;

import System.Threading;

public class Program
  public static async method Main(): Task
    var i := 0;
    while i < 3 do
      using var t := Domain.Spawn(lambda() => new Mutex());
      using var z := await t;
      i := i + 1;
    end while;
    Console.WriteLine(i);
  end Main;
end Program;
