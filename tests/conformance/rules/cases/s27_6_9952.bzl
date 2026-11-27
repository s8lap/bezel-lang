//! case: s27_6_9952
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a generic choice receiver copies the choice, whichever case it holds
//! rule: by copy for value-shaped receivers — a record, an enum, a copyable choice
//! cites: 27.6, 35.11, 35.5
//! expect: run
//! stdout: 797
//! notes: Harvested from the #9505 review (r43-rev-m243-9505, p8_choice). `Opt<string>` and `Opt<int>` are
//!   copyable choices (their payloads are a string and an int), so the reference copies the receiver at
//!   formation. `Tag` is 7 for `Some` and 9 for `None`. f is over `Some("abc")`: 7; g is over `None`: 9,
//!   times 10 is 90; h is over `Opt<int>.Some(3)`: 7, times 100 is 700. 7 + 90 + 700 = 797.
module Conf;

public choice Opt<T>
  Some(v: T),
  None;
  public method Tag(): int
    return (case this of Some(var x) => 7, _ => 9);
  end Tag;
end Opt;

public class Program
  private static method Mk(o: Opt<string>): () -> int
    var f: () -> int := o.Tag;
    return f;
  end Mk;

  public static method Main()
    var f := Program.Mk(Opt<string>.Some("abc"));
    var g := Program.Mk(Opt<string>.None);
    var o2 := Opt<int>.Some(3);
    var h: () -> int := o2.Tag;
    Console.WriteLine(f() + g() * 10 + h() * 100);
  end Main;
end Program;
