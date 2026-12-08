//! case: l6_8_5605
//! doc: stdlib
//! section: 6.8
//! title: a ChannelSender is admitted as the single owned arg and carries the rest
//!   over the channel
//! rule: public static method Spawn<A>(entry: (owned A) -> (), owned arg: A): owned
//!   Task
//! cites: 6.9, 30.14
//! expect: run
//! output: 5
//! issue: 10241
//! notes: The stdlib's third remedy: the entry sends 5 over the channel; the
//!   receiver prints 5.
module M;
import System;
import System.Threading;
public class W
  public static method Run(owned tx: ChannelSender<int>)
    using var s := move tx;
    s.Send(5);
  end Run;
end W;
public class C
  public static async method Main(): Task<int>
    using var ch := new Channel<int>();
    using var t := Domain.Spawn(W.Run, ch.NewSender());
    Console.WriteLine(await ch.Receive());
    await t;
    return 0;
  end Main;
end C;
