// An awaited result keeps a CancellationToken; the token's source ends first.
module M;
import System;
import System.Threading;
public sealed class Item
  public N: int := 7;
  destructor Console.WriteLine("item disposed"); end destructor;
end Item;
record Pair(It: Item, K: int);
sealed class Watcher
  private _ct: CancellationToken;
  public constructor(ct: CancellationToken) _ct := ct; end constructor;
  public method Stop(): bool => _ct.IsCancellationRequested;
end Watcher;
class Program
  static async method Make(ct: CancellationToken): OwningTask<Watcher>
    await Task.Delay(1);
    return new Watcher(ct);
  end Make;
  public static async method Main(): Task
    var w: Watcher? := null;
    do
      using var s := new CancellationTokenSource();
      w := await Make(s.Token);
    end;
    Console.WriteLine(w!.Stop());
  end Main;
end Program;
