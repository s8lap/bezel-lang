//! case: s30_15_9989
//! doc: spec
//! section: 30.15
//! title: a choice payload comes intact through a held Receive() task
//! rule: Receive() is asynchronous — OwningTask<T> for class-typed T (Pattern B:
//!   awaiting transfers ownership of the item to the receiver), Task<T>
//!   otherwise
//! cites: 30.15, 30.14
//! expect: run
//! output: 31
//! issue: 10923
//! notes: Trace: Some(31) is sent, the held task is awaited, the arm prints 31. Base prints an empty line.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public choice Q
  Some(V: int),
  None;
end Q;
public class Program
  public static async method Main(): Task
    using var ch := new Channel<Q>();
    using var tx := ch.NewSender();
    tx.Send(Q.Some(31));
    using var t := ch.Receive();
    var q := await t;
    case q of
      Some(var v) => Console.WriteLine(v),
      None => Console.WriteLine("none")
    end case;
  end Main;
end Program;
