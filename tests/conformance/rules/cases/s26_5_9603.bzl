//! case: s26_5_9603
//! doc: spec
//! section: 26.5
//! title: an extension over Object supplies its member to Mutex, CancellationTokenSource,
//!   AtomicInteger
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 8.1
//! expect: run
//! stdout: 3
//! notes: Harvested from rev-m77 (rev_m77_a; #10529). Every class has Object as its implicit base
//!   type (section 8.1), so a heap class from the standard library with no member Xyz takes
//!   the Object extension's.
module Conf;
import System.Threading;
// trace: Mutex, CancellationTokenSource and AtomicInteger<int> are classes with no instance member
//   named Xyz, so rule 1 does not commit instance resolution. Rule 2 searches extension blocks
//   on the receiver's type, base types (Object) or interfaces, so extension Object supplies
//   Xyz. Each call returns 1: 1 + 1 + 1 = 3 printed.
public extension Object
  public method Xyz(): int => 1;
end;
public class Program
  public static method Main(): int
    var total := 0;
    using var m: Mutex := new Mutex();
    using var c: CancellationTokenSource := new CancellationTokenSource();
    using var a: AtomicInteger<int> := new AtomicInteger<int>(0);
    total := total + m.Xyz() + c.Xyz() + a.Xyz();
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
