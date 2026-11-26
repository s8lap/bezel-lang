//! case: s30_13_9820
//! doc: spec
//! section: 30.13
//! title: an async Main's synchronous prefix does not overlap a continuation it woke
//! rule: at any instant, at most one continuation belonging to a domain is running, and a continuation, once started, runs without interruption from the domain's other work until it suspends at an `await`, completes, or propagates an exception (*run-to-completion*).
//! cites: 30.13, 33.2, 30.1, 30.15
//! expect: run
//! output: count 4000000
//! notes: Harvested from the #9377/#9195 review (r43-rev-c80-9377; the #9195 repro). Hand trace. Calling the async `P` runs it synchronously to its first await of an incomplete task (30.1): `SendAsync(1)` fills the capacity-1 buffer and completes, `SendAsync(2)` parks, so P suspends. `Main` is the main domain's first continuation (33.2), and P's resumption is another main-domain continuation, so the two never overlap. `TryReceive` returns item 1, which frees a slot and queues P's continuation; it cannot run while Main's continuation runs its 2000000-iteration loop. At `await p` Main suspends, P resumes, finishes `SendAsync(2)` and runs its own 2000000-iteration loop, so every increment of the shared static survives. If the two loops overlapped, increments of `C.count` would be lost and the total would be below 4000000.
module Conf;

import System.Threading;

public static class C
  public static count: int := 0;

  public static async method P(owned tx: ChannelSender<int>): Task
    using var sender := move tx;
    await sender.SendAsync(1);
    await sender.SendAsync(2);
    for var i in 1..2000000 do
      C.count := C.count + 1;
    end;
  end P;
end C;

public class Program
  public static async method Main(): Task
    using var ch := new Channel<int>(1);
    var s := ch.NewSender();
    using var p := C.P(move s);
    var item: int? := null;
    if not ch.TryReceive(out item) then
      Console.WriteLine("no item");
    end;
    for var i in 1..2000000 do
      C.count := C.count + 1;
    end;
    await p;
    Console.WriteLine($"count {C.count}");
  end Main;
end Program;
