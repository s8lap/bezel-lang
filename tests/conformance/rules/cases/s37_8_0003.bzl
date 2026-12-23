//! case: s37_8_0003
//! doc: spec
//! section: 37.8
//! title: a string sent twice through a generic helper is still the caller's to read
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any
//!   live location refers to it
//! cites: 30.15, 14.1
//! expect: run
//! stdout: 2070
//! notes: rv-11097 probes/c7_gloc_str
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class G
  public static method Put<T>(tx: ChannelSender<T>, x: T): T where T: sendable
    var y: T := x;
    tx.Send(y);
    y := x;
    tx.Send(y);
    return y;
  end Put;
end G;
public class P
  public static method L(s: string?): int => (if s = null then 0 else s!.Length);
  static async method Work(k: int): Task<int>
    var t := 0;
    using var ch := new Channel<string>();
    using var tx := ch.NewSender();
    var w := G.Put<string>(tx, "a" + k.ToString());
    if ch.TryReceive(out var r) then t := t + P.L(r!); end if;
    if ch.TryReceive(out var r2) then t := t + P.L(r2!); end if;
    t := t + P.L(w);
    return t;
  end Work;
  public static async method Main(): Task<int>
    var tot := 0;
    for var k in 0..<200 do tot := tot + await P.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end P;
