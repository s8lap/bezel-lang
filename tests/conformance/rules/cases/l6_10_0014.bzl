//! case: l6_10_0014
//! doc: stdlib
//! section: 6.10
//! title: Join on a cancelled scope completes when every child returns normally
//! rule: Cancelling the scope is not itself a fault; ... where every child returned normally `Join` completes normally
//! cites: 6.10
//! expect: run
//! stdout: joined True
//! issue: 8668
module Conf;

import System.Threading;

public class Program
  static async method Quiet(t: CancellationToken): Task
    while not t.IsCancellationRequested do
      await Task.Delay(5);
    end while;
  end Quiet;

  public static async method Main(): Task
    try
      await using var scope := new TaskScope();
      var tok := scope.Token;
      scope.Spawn(lambda() => Quiet(tok));
      scope.Cancel();
      await scope.Join();
      Console.WriteLine($"joined {tok.IsCancellationRequested}");
    catch
      OperationCanceledException => Console.WriteLine("cancelled")
    end try;
  end Main;
end Program;
