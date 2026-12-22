//! case: s5_1_9981
//! doc: spec
//! section: 5.1
//! title: in-range integer constants convert to T at an Atomic constructor
//! rule: **Constant narrowing.** An expression of integer type that is a compile-time constant
//!   ([§17.14](#sec-constant-expressions)) implicitly converts to any integer type whose
//!   range contains its value
//! cites: 5.1
//! expect: run
//! output: 200 0 -3 5 5 x 3
//! notes: stdlib §6.4 declares `constructor(initial: T)`. r49-10914 candidate atomic_constants
//!   (#10916).
module Conf;
import System;
import System.Threading;
public class Program
  public static method Main(): int
    using var a := new Atomic<byte>(200);
    using var b := new Atomic<byte>(0);
    using var c := new Atomic<sbyte>(-3);
    using var d := new Atomic<long>(5);
    using var e := new Atomic<ulong>(5);
    using var f := new Atomic<char>('x');
    using var g := new AtomicInteger<ushort>(1 + 2);
    Console.WriteLine($"{a.Value} {b.Value} {c.Value} {d.Value} {e.Value} {f.Value} {g.Value}");
    return 0;
  end Main;
end Program;
