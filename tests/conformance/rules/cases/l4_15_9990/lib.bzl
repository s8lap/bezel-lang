module Lib;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
public class H0
  public owned Buf: OwningBuffer<int>;
  public owned Arr: Array<int>;
  public constructor()
    Buf := new OwningBuffer<int>(2);
    Buf[0] := 7;
    Buf[1] := 8;
    Arr := new Array<int>();
    Arr.Add(7);
    Arr.Add(8);
  end constructor;
  public method Get(): ReadOnlySpan<int> => new ReadOnlySpan<int>(Buf, 0, 2);
end H0;
