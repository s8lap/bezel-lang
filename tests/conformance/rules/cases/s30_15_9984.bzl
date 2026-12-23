//! case: s30_15_9984
//! doc: spec
//! section: 30.15
//! title: records from ReceiveAll() stored in an Array stay intact after the drain
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: 50\nitem-0\nitem-49
//! notes: Trace: 50 records are sent and drained in order into l; later allocations do not touch them.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record SBox(Value: string);
public class Program
  public static async method Main(): Task
    using var ch := new Channel<SBox>();
    using var l := new Array<SBox>();
    do
      using var tx := ch.NewSender();
      for var i in 0..<50 do
        tx.Send(new SBox($"item-{i}"));
      end for;
    end;
    await for var b in ch.ReceiveAll() do
      l.Add(b);
    end for;
    var other := new Array<string>();
    for var i in 0..<50 do
      other.Add($"noise-{i}");
    end for;
    Console.WriteLine(l.Count);
    Console.WriteLine(l[0].Value);
    Console.WriteLine(l[49].Value);
  end Main;
end Program;
