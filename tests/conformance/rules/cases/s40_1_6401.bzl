//! case: s40_1_6401
//! doc: spec
//! section: 40.1
//! title: a static owned field does not bound a scoped callback over the receiver
//! rule: directly assigned to (or initializes) an `owned` field of `this`
//! cites: 22.12, 40.1
//! expect: reject
//! diagnostic: closure
module Conf;
import System.Threading;
import System.Threading.Tasks;

public class K
  private static owned _run: Task? := null;
  private _n: int := 5;

  public static async method RunAfter(first: Task, scoped next: () -> ()): owned Task
    await first;
    next();
  end RunAfter;

  public method Hit()
    _n := _n + 1;
    Console.WriteLine(_n);
  end Hit;

  public method Start(first: Task)
    _run := K.RunAfter(first, lambda() => this.Hit());
  end Start;

  public static async method Wait(): Task
    if _run <> null then await _run!; end;
  end Wait;
end K;

public class Program
  public static async method Main(): Task
    using var source := new TaskCompletionSource<int>();
    do
      using var k := new K();
      k.Start(source.Task);
    end;
    source.SetResult(1);
    await K.Wait();
  end Main;
end Program;
