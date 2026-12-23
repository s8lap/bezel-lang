//! case: s30_15_9981
//! doc: spec
//! section: 30.15
//! title: a choice with a record payload received in an async method keeps its string
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: 240
//! notes: Trace: lengths of abc0..abc49 are 4 for ten values and 5 for forty, sum 240.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public record SBox(Value: string);
public choice RQ
  Box(B: SBox),
  Nil;
end RQ;
public class Program
  static async method Step(ch: Channel<RQ>, tx: ChannelSender<RQ>, i: int): Task<int>
    tx.Send(RQ.Box(new SBox($"abc{i}")));
    var v := await ch.Receive();
    case v of
      Box(var b) => return b.Value.Length;,
      Nil => return 0;
    end case;
  end Step;
  public static async method Main(): Task
    using var ch := new Channel<RQ>();
    using var tx := ch.NewSender();
    var n := 0;
    for var i in 0..<50 do
      n := n + await Step(ch, tx, i);
    end for;
    Console.WriteLine(n);
  end Main;
end Program;
