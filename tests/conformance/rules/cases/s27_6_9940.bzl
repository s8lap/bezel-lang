//! case: s27_6_9940
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a choice receiver keeps its value at formation across reassignment
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! output: 7650
//! notes: Harvested from the #9363 review (r43-rev-m168-9363, p01_string_twice_reassign). Shape is a copyable
//!   choice (int and string payloads), so `v.Size` and `v.Scaled` capture a COPY of `v`. Trace per
//!   iteration i: the copy is Named("abcde" + i), of length 5 + d (d the digit count of i); the reassignments
//!   of `s` afterwards change nothing the references see. Via adds 1, Read adds 2 * (5 + d), ReadH adds
//!   3 * (5 + d): 26 + 5d per iteration; the digit counts over 0..199 sum to 490, so
//!   200 * 26 + 5 * 490 = 7650. A capture by reference to `s` would read the reassigned values instead.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
  public method Scaled(k: int): int => Size() * k;
end Shape;

public class Holder
  public sizeFn: (() -> int)? := null;
  public scaledFn: ((int) -> int)? := null;

  public method Via(v: Shape): int
    sizeFn := v.Size;
    scaledFn := v.Scaled;
    return 1;
  end Via;

  public method Read(): int => sizeFn!() + sizeFn!();
  public method ReadScaled(): int => scaledFn!(3);
end Holder;

public class Program
  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      using var h := new Holder();
      do
        var s := Shape.Named("abcde" + i.ToString());
        total := total + h.Via(s);
        s := Shape.Circle(1000);
        s := Shape.Named("zzzzzzzzzzzzzzzzzzzz");
      end;
      total := total + h.Read() + h.ReadScaled();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
