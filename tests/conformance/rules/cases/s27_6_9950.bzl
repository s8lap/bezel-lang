//! case: s27_6_9950
//! doc: spec
//! section: 27.6
//! title: bound method references over generic record receivers each capture their own receiver
//! rule: by copy for value-shaped receivers — a record, an enum, a copyable choice
//! cites: 27.6, 14.1, 9.1
//! expect: run
//! stdout: 10007100
//! notes: Harvested from the #9505 review (r43-rev-m243-9505, p1_twice). Three references are formed over two
//!   receivers of one instantiation, `Box<string>`, one receiver twice (a.Key, b.Key, a.Key). Each captures
//!   its receiver's copy, so f() is 100, g() is 7 and h() is 100. 100 + 7 * 1000 + 100 * 100000 =
//!   10007100.
module Conf;

public record Box<T>(V: T, K: int)
  public method Key(): int => K;
end Box;

public class Program
  public static method Main()
    var a := new Box<string>("v", 100);
    var b := new Box<string>("w", 7);
    var f: () -> int := a.Key;
    var g: () -> int := b.Key;
    var h: () -> int := a.Key;
    Console.WriteLine(f() + g() * 1000 + h() * 100000);
  end Main;
end Program;
