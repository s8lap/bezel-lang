//! case: s30_14_9943
//! doc: spec
//! section: 30.14
//! title: a string sent as a choice payload that is never received stays readable by the sender
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: 240
module Conf;

import System;
import System.Threading;
import System.Threading.Tasks;

public choice Q
  Some(V: string),
  Nil;
end Q;
public class Program
  static method P(tx: ChannelSender<Q>, s: string)
    tx.Send(Q.Some(s));
  end P;
  static method Step(i: int): int
    using var ch := new Channel<Q>();
    using var tx := ch.NewSender();
    var s := $"abc{i}";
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
