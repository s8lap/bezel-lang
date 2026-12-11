//! case: s7_5_9602
//! doc: spec
//! section: 7.5
//! title: a null-conditional read of a generic field instantiated at a record, int? and string?
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 14.1, 8.5
//! expect: run
//! output: Pt(x: 1, y: 2) 5
//!   7 5
//!   opt 5
//! notes: Harvested from rev-m106 (a7_record_arg; #10503). Box<T>.v is read through ?. at T := Pt,
//!   int? and string?.
module Conf;
// trace: q1 non-null, so q1?.v is the Pt value (renders as the positional record Pt(x: 1, y: 2),
//   section 8.5) and q1?.n is 5. q2 is a Box<int?> holding 7: q2?.v is 7 (a nullable of a
//   nullable is the same nullable) and renders 7; n is 5. q3 holds "opt": renders opt, n is 5.
//   Three lines.
public record Pt(x: int, y: int);
public class Box<T>
  public v: T;
  public n: int;
  public constructor(x: T) v := x; n := 5; end constructor;
end Box;
public class Program
  public static method Main()
    using var b1 := new Box<Pt>(new Pt(1, 2));
    using var b2 := new Box<int?>(7);
    using var b3 := new Box<string?>("opt");
    var q1: Box<Pt>? := b1;
    var q2: Box<int?>? := b2;
    var q3: Box<string?>? := b3;
    Console.WriteLine($"{q1?.v} {q1?.n}");
    Console.WriteLine($"{q2?.v} {q2?.n}");
    Console.WriteLine($"{q3?.v} {q3?.n}");
  end Main;
end Program;
