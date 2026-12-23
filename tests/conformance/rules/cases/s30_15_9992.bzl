//! case: s30_15_9992
//! doc: spec
//! section: 30.15
//! title: an exception between two receive awaits leaves the unread item in the channel
//! rule: An item being handed to the waiter at the instant of disposal is returned to
//!   the channel's head (an internal give-back; items remain exactly-once).
//! cites: 30.5
//! expect: run
//! stdout: bad=0
//! notes: rv-10923-r2 probes (r44-w79/rv) p1/throw_between_int; the unread-after-dequeue arm follows the #1604 ruling (give back unless the result was read)
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class C
  static method S(v: int): string => $"s{v}";
  static method Thr() throw new InvalidOperationException("x"); end Thr;
  static async method Step(i: int): Task<string>
    using var ch := new Channel<int>();
    using var tx := ch.NewSender();
    var r := "";
    tx.Send(1); tx.Send(2);
    try using var a := ch.Receive(); using var b := ch.Receive(); var v := await b; r := S(v); Thr(); var w := await a; r := r + S(w);
    catch InvalidOperationException => r := r + "f"; end;
    r := r + "|";
    while ch.Count > 0 do r := r + S(await ch.Receive()); end;
    return r;
  end Step;
  public static async method Main(): Task<int>
    var bad := 0; var first := "";
    for var i in 0..<30 do var s := await Step(i); if s <> "s2f|s1" then bad := bad + 1; if bad = 1 then first := s; end; end; end;
    Console.WriteLine($"bad={bad}{first}");
    return 0;
  end Main;
end C;
