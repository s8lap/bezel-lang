//! case: s30_15_9986
//! doc: spec
//! section: 30.15
//! title: Receive() in a generic method gives the record of the instantiation
//! rule: Receive() is asynchronous — OwningTask<T> for class-typed T (Pattern B:
//!   awaiting transfers ownership of the item to the receiver), Task<T>
//!   otherwise
//! cites: 30.15, 14
//! expect: run
//! output: 4 9
//! issue: 10923
//! notes: Trace: Next<Pair> awaits the one item sent and returns it. Base prints garbage.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record Pair(A: int, B: int);
public class Program
  static async method Next<T>(ch: Channel<T>): Task<T> where T: sendable
    var v := await ch.Receive();
    return v;
  end Next;
  public static async method Main(): Task
    using var ch := new Channel<Pair>();
    using var tx := ch.NewSender();
    tx.Send(new Pair(4, 9));
    var p := await Next<Pair>(ch);
    Console.WriteLine($"{p.A} {p.B}");
  end Main;
end Program;
