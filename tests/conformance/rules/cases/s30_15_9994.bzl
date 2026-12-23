//! case: s30_15_9994
//! doc: spec
//! section: 30.15
//! title: a fault in a nested WhenAll leaves only the never-read items in the channel
//! rule: An item being handed to the waiter at the instant of disposal is returned to
//!   the channel's head (an internal give-back; items remain exactly-once).
//! cites: 30.5
//! expect: run
//! stdout: bad=0
//! notes: rv-10923-r2 probes (r44-w79/rv) p1/nest_fault_inner_read_int; the unread-after-dequeue arm follows the #1604 ruling (give back unless the result was read)
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class C
  static method S(v: int): string => $"s{v}";
  static async method BadL(): Task<int> await Task.Delay(1); throw new InvalidOperationException("b"); end BadL;
  static async method Step(i: int): Task<string>
    using var ch := new Channel<int>();
    using var tx := ch.NewSender();
    var r := "";
    tx.Send(1); tx.Send(2); tx.Send(3);
    do
      using var a := ch.Receive(); using var b := ch.Receive(); using var c := ch.Receive(); using var x := BadL();
      using var t1 := new Array<Task<int>>(); t1.Add(a); t1.Add(b);
      using var t2 := new Array<Task<int>>(); t2.Add(c); t2.Add(x);
      using var i1 := Task.WhenAll(t1); using var i2 := Task.WhenAll(t2);
      using var tt := new Array<Task<Array<int>>>(); tt.Add(i1); tt.Add(i2);
      using var all := Task.WhenAll(tt);
      try var rs := await all; r := "no"; catch InvalidOperationException => r := "f"; end;
      var q := await i1; r := r + S(q[0]) + S(q[1]);
    end;
    r := r + "|";
    while ch.Count > 0 do r := r + S(await ch.Receive()); end;
    return r;
  end Step;
  public static async method Main(): Task<int>
    var bad := 0; var first := "";
    for var i in 0..<30 do var s := await Step(i); if s <> "fs1s2|s3" then bad := bad + 1; if bad = 1 then first := s; end; end; end;
    Console.WriteLine($"bad={bad}{first}");
    return 0;
  end Main;
end C;
