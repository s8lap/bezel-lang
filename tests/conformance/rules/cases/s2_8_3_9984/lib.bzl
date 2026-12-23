module Lib;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
public class Bs<JsonOptions>
  public V: JsonOptions;
  public constructor(v: JsonOptions)
    V := v;
  end constructor;
  public method Fn(f: (JsonOptions) -> int): int => f(V);
end Bs;
