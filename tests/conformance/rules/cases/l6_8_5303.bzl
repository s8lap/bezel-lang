//! case: l6_8_5303
//! doc: stdlib
//! section: 6.8
//! title: an owned class result crosses the join as an OwningTask from a zero-parameter method reference
//! rule: public static method Spawn<R>(entry: () -> owned R): owned OwningTask<R>
//!   where R: sendable, class;
//! cites: 30.14
//! expect: run
//! output: 9
//! issue: 10210
//! notes: The class-result row `Spawn<R>(entry: () -> owned R)`: the awaiter owns
//!   the Box and prints its Value 9. Green on the base and tip.
module Conf;

import System.Threading;

public sealed class Box
  public Value: int;
  public constructor(value: int) Value := value; end constructor;
end Box;

public class Program
  public static method MakeBox(): owned Box => new Box(9);

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.MakeBox);
    using var b := await t;
    Console.WriteLine(b.Value);
  end Main;
end Program;
