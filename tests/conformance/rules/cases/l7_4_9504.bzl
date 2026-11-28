//! case: l7_4_9504
//! doc: stdlib
//! section: 7.4
//! title: a user TextReader subclass behind a TextReader-typed local answers its own values in a loop
//! rule: User code may derive from `TextReader`
//! cites: 7.4, 12.4, 14
//! expect: run
//! output: 600
//! notes: Harvested from the #9806 review (r43-rev-c273-9806, probe p2, with the Console.In line left out).
//!   Each of the 300 iterations adds 1 for the non-null ReadLine and 1 for Read() through the TextReader-
//!   typed local t: 600. The reader is created and disposed 300 times under using var.
module Conf;
import System.IO;

public class A: TextReader
  public override method Read(): int
    return 1;
  end Read;
  public override method ReadLine(): string?
    return "A-line";
  end ReadLine;
end A;

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 300 do
      using var a := new A();
      var s := a.ReadLine();
      if s <> null then total += 1; end;
      var t: TextReader := a;
      total += t.Read();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
