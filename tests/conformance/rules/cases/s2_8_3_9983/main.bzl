//! case: s2_8_3_9983
//! doc: spec
//! section: 2.8.3
//! title: an imported JsonOptions value crosses a channel declared by the importer
//! rule: may freely use values of any public type reachable through A's public surface
//! cites: 2.8.3, 30.14
//! expect: run
//! output: 9\n9\n9
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: every JsonOptions is built with MaxDepth 9.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
import Lib;
public class C
  public static async method Main(): Task<int>
    using var ch := new Channel<JsonOptions>();
    using var tx := ch.NewSender();
    tx.Send(Lib.H.Make());
    Lib.H.Snd(tx);
    var v := await ch.Receive();
    Console.WriteLine(v.MaxDepth);
    var w := await ch.Receive();
    Console.WriteLine(w.MaxDepth);
    using var c2 := new Channel<Lib.Pk>();
    using var t2 := c2.NewSender();
    t2.Send(Lib.H.Pack());
    var p := await c2.Receive();
    Console.WriteLine(p.V.MaxDepth);
    return 0;
  end Main;
end C;
