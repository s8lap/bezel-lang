//! case: s30_15_9988
//! doc: spec
//! section: 30.15
//! title: an inline array comes intact through a held Receive() task
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: 4 5 6
//! issue: 10923
//! notes: Trace: the array [4, 5, 6] crosses as a copy. Base prints garbage.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class Program
  public static async method Main(): Task
    using var ch := new Channel<[3]int>();
    using var tx := ch.NewSender();
    var a: [3]int := [4, 5, 6];
    tx.Send(a);
    using var t := ch.Receive();
    var v := await t;
    Console.WriteLine($"{v[0]} {v[1]} {v[2]}");
  end Main;
end Program;
