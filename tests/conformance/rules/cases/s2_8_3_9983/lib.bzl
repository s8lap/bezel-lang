module Lib;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
public record Pk(A: int, V: JsonOptions);
public class H
  public static method Make(): JsonOptions => new JsonOptions(true, 3, false, false, 9);
  public static method Pack(): Pk => new Pk(1, new JsonOptions(true, 3, false, false, 9));
  public static method Snd(tx: ChannelSender<JsonOptions>)
    tx.Send(new JsonOptions(true, 3, false, false, 9));
  end Snd;
end H;
