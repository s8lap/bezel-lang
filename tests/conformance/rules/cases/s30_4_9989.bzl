//! case: s30_4_9989
//! doc: spec
//! section: 30.4
//! title: a Receive() task in a faulted WhenAll still gives its item to a later await
//! rule: A Task or Task<T> may be awaited from multiple places, sequentially or
//!   concurrently. Every awaiter sees the same eventual state
//! cites: 30.4, 30.15
//! expect: run
//! output: fault\nkept\n0
//! notes: Trace: WhenAll faults by the other task; a had its item and awaiting it again gives kept; the channel is empty.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class Program
  static async method Bad(): Task<string>
    await Task.Delay(0);
    throw new InvalidOperationException("x");
  end Bad;
  public static async method Main(): Task
    using var ch := new Channel<string>();
    using var tx := ch.NewSender();
    tx.Send("kept");
    using var a := ch.Receive();
    using var b := Bad();
    using var ts := new Array<Task<string>>();
    ts.Add(a);
    ts.Add(b);
    using var all := Task.WhenAll(ts);
    try
      var rs := await all;
      Console.WriteLine("all");
    catch InvalidOperationException =>
      Console.WriteLine("fault");
    end try;
    var v := await a;
    Console.WriteLine(v);
    Console.WriteLine(ch.Count);
  end Main;
end Program;
