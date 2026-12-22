//! case: l6_10_0015
//! doc: stdlib
//! section: 6.10
//! title: Join re-raises a child's OperationCanceledException after Cancel
//! rule: a child that raises `OperationCanceledException` has faulted like any other
//! cites: 6.10
//! expect: run
//! stdout: cancelled
//! issue: 8668
module Conf;

import System.Threading;

public class Program
  static async method Loud(t: CancellationToken): Task
    while true do
      t.ThrowIfCancellationRequested();
      await Task.Delay(5);
    end while;
  end Loud;

  public static async method Main(): Task
    try
      await using var scope := new TaskScope();
      var tok := scope.Token;
      scope.Spawn(lambda() => Loud(tok));
      scope.Cancel();
      await scope.Join();
      Console.WriteLine($"joined {tok.IsCancellationRequested}");
    catch
      OperationCanceledException => Console.WriteLine("cancelled")
    end try;
  end Main;
end Program;
