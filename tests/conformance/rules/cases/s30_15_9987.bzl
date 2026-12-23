//! case: s30_15_9987
//! doc: spec
//! section: 30.15
//! title: a Receive() task awaited in another method gives the record that was sent
//! rule: Receive() is asynchronous — OwningTask<T> for class-typed T (Pattern B:
//!   awaiting transfers ownership of the item to the receiver), Task<T>
//!   otherwise
//! cites: 30.15, 30.4
//! expect: run
//! output: 3 abc
//! issue: 10923
//! notes: Trace: Read awaits the task t and prints the record sent before. Base crashes.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record Item(N: int, S: string);
public class Program
  static async method Read(t: Task<Item>): Task
    var v := await t;
    Console.WriteLine($"{v.N} {v.S}");
  end Read;
  public static async method Main(): Task
    using var ch := new Channel<Item>();
    using var tx := ch.NewSender();
    tx.Send(new Item(3, "abc"));
    using var t := ch.Receive();
    await Read(t);
  end Main;
end Program;
