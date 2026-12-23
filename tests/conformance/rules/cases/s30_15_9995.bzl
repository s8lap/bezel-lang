//! case: s30_15_9995
//! doc: spec
//! section: 30.15
//! title: items read through a second aggregate are not returned a second time
//! rule: An item being handed to the waiter at the instant of disposal is returned to
//!   the channel's head (an internal give-back; items remain exactly-once).
//! cites: 30.5
//! expect: run
//! stdout: bad=0
//! notes: rv-10923-r2 probes (r44-w79/rv) p1/two_agg_mix_rec; the unread-after-dequeue arm follows the #1604 ruling (give back unless the result was read)
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record SBox(Value: string);
public class C
  static method S(v: SBox): string => v.Value;
  static async method BadL(): Task<SBox> await Task.Delay(1); throw new InvalidOperationException("b"); end BadL;
  static async method Step(i: int): Task<string>
    using var ch := new Channel<SBox>();
    using var tx := ch.NewSender();
    var r := "";
    tx.Send(new SBox($"s{1}")); tx.Send(new SBox($"s{2}"));
    do
      using var a := ch.Receive(); using var b := ch.Receive(); using var x := BadL();
      using var t1 := new Array<Task<SBox>>(); t1.Add(a); t1.Add(x);
      using var t2 := new Array<Task<SBox>>(); t2.Add(b); t2.Add(a);
      using var all := Task.WhenAll(t1); using var al2 := Task.WhenAll(t2);
      try var rs := await all; r := "no"; catch InvalidOperationException => r := "f"; end;
      var q := await al2; r := r + S(q[0]) + S(q[1]);
    end;
    r := r + "|";
    while ch.Count > 0 do r := r + S(await ch.Receive()); end;
    return r;
  end Step;
  public static async method Main(): Task<int>
    var bad := 0; var first := "";
    for var i in 0..<30 do var s := await Step(i); if s <> "fs2s1|" then bad := bad + 1; if bad = 1 then first := s; end; end; end;
    Console.WriteLine($"bad={bad}{first}");
    return 0;
  end Main;
end C;
