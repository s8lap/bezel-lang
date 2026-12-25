module Lib;
import System;
import System.Threading.Tasks;
public class Bx
  private owned _t: Task := Task.Delay(0);
  public property [i: int]: Task => this._t;
end Bx;
