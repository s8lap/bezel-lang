//! case: s28_14_9949
//! doc: spec
//! section: 28.14
//! title: an async method returning an owned OwningTask keeps no subscription on an owned event
//! rule: no forward in its body is severed by the returned object
//! cites: 28.14, 30.5
//! expect: reject
//! diagnostic: scoped
module Conf;

import System.Threading.Tasks;

public class Hub
  private owned readonly _changed: EventSource<double> := new();
  public async method SubAsync(scoped h: (double) -> ()): owned OwningTask<Subscription>
    return _changed.Subscribe(h);
  end SubAsync;
end Hub;
public class Program
  public static method Main()
    Console.WriteLine("done");
  end Main;
end Program;
