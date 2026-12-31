//! case: s39_3_7985
//! doc: spec
//! section: 39.3
//! title: the `await` of a disposal does not close the window that the disposal opens
//! rule: An `await` whose operand is the disposal's own `DisposeAsync()` call belongs to the disposal
//! cites: 39.3, 37.9
//! expect: reject
//! diagnostic: disposed
//! issue: 11632
module Conf;

import System.Threading.Tasks;

public class Res: IAsyncDisposable
  public N: int := 1;

  public async method DisposeAsync(): Task
    await Task.Delay(1);
    N := -7;
  end DisposeAsync;
end Res;

public class Holder
  public owned F: Res := new Res();

  public async method Go(): Task<int>
    await F.DisposeAsync();
    return F.N;
  end Go;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    Console.WriteLine(h.Go().Result);
  end Main;
end Program;
