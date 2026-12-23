//! case: s30_15_9990
//! doc: spec
//! section: 30.15
//! title: a record with a string field comes intact through a held Receive() task
//! rule: A sendable value crosses as a copy.
//! cites: 30.14, 30.15
//! expect: run
//! output: item-0\nitem-10\nitem-20\nitem-30\nitem-40
//! issue: 10923
//! notes: Trace: each turn sends one record and awaits the held task for it; every tenth prints. Base prints empty lines.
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
    for var i in 0..<50 do
      tx.Send(new SBox($"item-{i}"));
      using var t := ch.Receive();
      var v := await t;
      if i mod 10 = 0 then Console.WriteLine(v.Value); end if;
    end for;
  end Main;
end Program;
