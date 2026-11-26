//! case: l9_6_9920
//! doc: stdlib
//! section: 9.6
//! title: String.IsEmpty reads true for the empty string and false otherwise, on every receiver form
//! rule: // Length = 0 — §3.3's spelling (O(1))
//! cites: 9.6, 3.3
//! expect: run
//! output: True
//!   False
//!   True
//!   False
//!   False
//!   True
//!   True
//!   False
//!   False
//! issue: 2348
module Conf;

public class Program
  private static readonly label: string := "L";

  private static method Mk(s: string): string
    return s;
  end Mk;

  public static method Main()
    Console.WriteLine("".IsEmpty);
    Console.WriteLine("x".IsEmpty);
    Console.WriteLine(label.IsEmpty = false);
    const n := 5;
    Console.WriteLine($"{n}".IsEmpty);
    Console.WriteLine(n.ToString().IsEmpty);
    Console.WriteLine($"".IsEmpty);
    Console.WriteLine(Mk("").IsEmpty);
    Console.WriteLine(Mk("w").IsEmpty);
    const w := "\U0001F600\U0001F600";
    Console.WriteLine(w.IsEmpty);
  end Main;
end Program;
