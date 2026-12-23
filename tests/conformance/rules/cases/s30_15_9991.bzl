//! case: s30_15_9991
//! doc: spec
//! section: 30.15
//! title: a receive task disposed unread on one path gives its item to the next receive
//! rule: An item being handed to the waiter at the instant of disposal is returned to
//!   the channel's head (an internal give-back; items remain exactly-once).
//! cites: 30.5
//! expect: run
//! stdout: bad=0
//! notes: rv-10923-r2 probes (r44-w79/rv) p1/cond_read_str; the unread-after-dequeue arm follows the #1604 ruling (give back unless the result was read)
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class C
  static method S(v: string): string => v;
  static async method Step(i: int): Task<string>
    using var ch := new Channel<string>();
    using var tx := ch.NewSender();
    var r := "";
    tx.Send($"s{1}"); tx.Send($"s{2}");
    for var k in 0..<2 do
      using var a := ch.Receive();
      if k = 1 then var v := await a; r := r + S(v); end;
    end;
    r := r + "|";
    while ch.Count > 0 do r := r + S(await ch.Receive()); end;
    return r;
  end Step;
  public static async method Main(): Task<int>
    var bad := 0; var first := "";
    for var i in 0..<30 do var s := await Step(i); if s <> "s1|s2" then bad := bad + 1; if bad = 1 then first := s; end; end; end;
    Console.WriteLine($"bad={bad}{first}");
    return 0;
  end Main;
end C;
