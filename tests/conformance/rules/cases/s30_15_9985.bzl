//! case: s30_15_9985
//! doc: spec
//! section: 30.15
//! title: an awaited Receive() task gives nothing back to the channel when disposed
//! rule: each item is received exactly once
//! cites: 30.15
//! expect: run
//! output: 5\nno item
//! issue: 1604
//! notes: Trace: the item was received by the await, so TryReceive finds none. Base returns the item a second time.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class Program
  public static async method Main(): Task
    using var ch := new Channel<int>();
    using var tx := ch.NewSender();
    tx.Send(5);
    do
      using var t := ch.Receive();
      Console.WriteLine(await t);
    end;
    if ch.TryReceive(out var again) then
      Console.WriteLine($"again {again}");
    else
      Console.WriteLine("no item");
    end if;
  end Main;
end Program;
