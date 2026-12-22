//! case: s30_14_9942
//! doc: spec
//! section: 30.14
//! title: a record received from a channel holds the string and the sender still reads its own
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: 240
//! issue: 10880
module Conf;

import System;
import System.Threading;
import System.Threading.Tasks;

public record SBox(Value: string);
public class Program
  static method P(tx: ChannelSender<SBox>, s: string)
    tx.Send(new SBox(s));
  end P;
  static async method Step(i: int): Task<int>
    using var ch := new Channel<SBox>();
    using var tx := ch.NewSender();
    var s := $"abc{i}";
    P(tx, s);
    var v := await ch.Receive();
    if v.Value <> s then Console.Write("differs"); end;
    return s.Length;
  end Step;
  public static async method Main(): Task<int>
    var total := 0;
    for var i in 0..<50 do total += await Step(i); end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
