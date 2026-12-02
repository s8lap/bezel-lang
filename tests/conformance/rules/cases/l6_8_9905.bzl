//! case: l6_8_9905
//! doc: stdlib
//! section: 6.8
//! title: aliases of a sendable record and of int cross the plain arg and result rows
//! rule: At those positions a `notnull` argument is a sendable value type
//! cites: 6.8, 27.8, 30.14
//! expect: run
//! output: 12
//! issue: 10137
module Conf;

import System.Threading;

public record P(N: int);

type PA := P;
type IA := int;

public class Worker
  public static method Run(x: PA): int
    return x.N;
  end Run;

  public static method RunI(x: IA): int
    return x;
  end RunI;

  public static method Res(n: int): PA
    return new P(n);
  end Res;
end Worker;

public class Program
  public static async method Main(): Task
    using var t := Domain.Spawn(Worker.Run, new P(3));
    using var u := Domain.Spawn(Worker.RunI, 4);
    using var w := Domain.Spawn(Worker.Res, 5);
    var r := await w;
    Console.WriteLine(await t + await u + r.N);
  end Main;
end Program;
