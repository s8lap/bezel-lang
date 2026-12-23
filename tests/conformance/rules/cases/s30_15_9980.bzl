//! case: s30_15_9980
//! doc: spec
//! section: 30.15
//! title: a received record copied to an outer local outlives the receiving block
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: item-29
//! notes: Trace: keep holds a copy of the last record, printed after the loop.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record SBox(Value: string);
public class Program
  public static async method Main(): Task
    using var ch := new Channel<SBox>();
    using var tx := ch.NewSender();
    var keep := new SBox("none");
    for var i in 0..<30 do
      tx.Send(new SBox($"item-{i}"));
      do
        var b := await ch.Receive();
        keep := b;
      end;
    end for;
    Console.WriteLine(keep.Value);
  end Main;
end Program;
