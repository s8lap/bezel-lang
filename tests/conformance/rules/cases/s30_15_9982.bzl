//! case: s30_15_9982
//! doc: spec
//! section: 30.15
//! title: two domains send 80 records and each is received exactly once
//! rule: each item is received exactly once
//! cites: 30.15, 30.2
//! expect: run
//! output: drained\n80 380
//! notes: Trace: two producers send abc0..abc39 each; lengths are 4 for i<10 and 5 above, sum 190 each. Order across senders is free.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record SBox(Value: string);
public class Program
  static method Produce(owned tx: ChannelSender<SBox>): int
    using var s := move tx;
    for var k in 0..<40 do
      var i := k;
      s.Send(new SBox($"abc{i}"));
    end for;
    return 0;
  end Produce;
  public static async method Main(): Task
    using var ch := new Channel<SBox>();
    var s1 := ch.NewSender();
    var s2 := ch.NewSender();
    using var p1 := Domain.Spawn(Program.Produce, move s1);
    using var p2 := Domain.Spawn(Program.Produce, move s2);
    var n := 0;
    var c := 0;
    try
      while true do
        if c mod 3 = 0 then await Task.Delay(0); end if;
        var v := await ch.Receive();
        n := n + v.Value.Length;
        c := c + 1;
      end while;
    catch ChannelClosedException =>
      Console.WriteLine("drained");
    end try;
    _ := await p1;
    _ := await p2;
    Console.WriteLine($"{c} {n}");
  end Main;
end Program;
