module Lib;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
public record Guid(X: int, Name: string);
public class H
  public F: Guid;
  public constructor()
    F := new Guid(41, "hi");
  end constructor;
  public method Get(): Guid => F;
  public method Take(n: Guid): int => n.X + 1;
  public property P: Guid => F;
  public static method Make(x: int): Guid => new Guid(x, "mk");
  public static method Opt(b: bool): Guid? => (if b then new Guid(3, "op") else null);
  public static method App(f: (Guid) -> int): int => f(new Guid(8, "ap"));
end H;
