module Lib;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public interface IMy: IEvent<int>
end IMy;
public class Src: IMy
  private owned _s: EventSource<int>;
  public constructor()
    _s := new EventSource<int>();
  end constructor;
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription => _s.Subscribe(handler);
  public method Fire(): () => _s.Raise(7);
end Src;
