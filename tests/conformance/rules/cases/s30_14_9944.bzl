//! case: s30_14_9944
//! doc: spec
//! section: 30.14
//! title: a send refused by a closed channel leaves the sender's string readable
//! rule: undelivered items disposed at the channel's disposal; the item disposed by a faulting send
//! cites: 30.14, 30.15
//! expect: run
//! output: 240
module Conf;

import System;
import System.Threading;
import System.Threading.Tasks;

public record SBox(Value: string);
public class Program
  static method P(tx: ChannelSender<SBox>, s: string)
    try tx.Send(new SBox(s)); catch Exception => Console.Write(""); end;
  end P;
  static method Step(i: int): int
    using var ch := new Channel<SBox>();
    using var tx := ch.NewSender();
    var s := $"abc{i}";
    ch.Close();
    P(tx, s);
    return s.Length;
  end Step;
  public static method Main(): int
    var total := 0;
    for var i in 0..<50 do total += Step(i); end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
