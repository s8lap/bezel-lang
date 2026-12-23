//! case: s30_15_9996
//! doc: spec
//! section: 30.15
//! title: receive tasks abandoned by WhenAny timeouts neither lose nor repeat an item
//! rule: Disposing a `Receive` task before an item has been dequeued into it
//!   deregisters the waiter; no message is consumed or lost
//! cites: 30.5
//! expect: run
//! stdout: bad=0
//! notes: rv-10923-r2 probes (r44-w79/rv) p1/timeouts_read_rec; the unread-after-dequeue arm follows the #1604 ruling (give back unless the result was read)
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record SBox(Value: string);
public class C
  static method S(v: SBox): string => v.Value;
  static async method Snd(ch: Channel<SBox>, i: int): Task
    using var tx := ch.NewSender();
    await Task.Delay(1); tx.Send(new SBox($"s{1}")); await Task.Delay(2); tx.Send(new SBox($"s{2}")); await Task.Delay(1); tx.Send(new SBox($"s{3}"));
  end Snd;
  static async method Step(i: int): Task<string>
    using var ch := new Channel<SBox>();
    using var tx := ch.NewSender();
    var r := "";
    using var p := Snd(ch, i); var got := 0; var z := 0;
    while got < 3 and z < 5000 do
      using var a := ch.Receive(); using var d := Task.Delay(1);
      using var t1 := new Array<Task>(); t1.Add(d); t1.Add(a);
      using var w := Task.WhenAny(t1); var x := await w; z := z + 1;
      if x = 1 then var v := await a; r := r + S(v); got := got + 1; end;
    end; await p;
    r := r + "|";
    while ch.Count > 0 do r := r + S(await ch.Receive()); end;
    return r;
  end Step;
  public static async method Main(): Task<int>
    var bad := 0; var first := "";
    for var i in 0..<30 do var s := await Step(i); if s <> "s1s2s3|" then bad := bad + 1; if bad = 1 then first := s; end; end; end;
    Console.WriteLine($"bad={bad}{first}");
    return 0;
  end Main;
end C;
