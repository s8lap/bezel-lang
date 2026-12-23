//! case: s30_4_9990
//! doc: spec
//! section: 30.4
//! title: a Receive() task of a record awaited twice gives the same item twice
//! rule: A Task or Task<T> may be awaited from multiple places, sequentially or
//!   concurrently. Every awaiter sees the same eventual state
//! cites: 30.4, 30.15
//! expect: run
//! output: 7 8\n7 8
//! issue: 10923
//! notes: Trace: the task pends before the send, completes with the one item and both awaits see it. Base prints garbage.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record Pair(A: int, B: int);
public class Program
  public static async method Main(): Task
    using var ch := new Channel<Pair>();
    using var tx := ch.NewSender();
    using var t := ch.Receive();
    tx.Send(new Pair(7, 8));
    var a := await t;
    Console.WriteLine($"{a.A} {a.B}");
    var b := await t;
    Console.WriteLine($"{b.A} {b.B}");
  end Main;
end Program;
